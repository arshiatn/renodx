// 0xB84E91DC (wh2_vfx_geomantic_mesh): the lines of the Lizardmen's geomantic web on the campaign map, added to the scene's light.
// The game cuts each color at 1, so its orange (2.5, 0.5, 0), yellow (2, 1.4, 0) and lime (0.8, 2, 0), all x 2, end as one
// yellow. This copy only leaves that cut out; the add-on draws it in the HDR modes, else the game's own bytes run
// (addon.cpp, BuildRuntimeData).

cbuffer camera : register(b0) {
  float3 camera_position : packoffset(c0);
  float4x4 inv_view_projection : packoffset(c30);
  float time_in_sec : packoffset(c35);
  float4 g_screen_size : packoffset(c37);
  float g_vpos_texel_offset : packoffset(c38);
  float4 g_viewport_dimensions : packoffset(c39);
  float2 g_viewport_origin : packoffset(c40);
}

cbuffer rigid_config_PS : register(b1) {
  uint g_material_offset : packoffset(c5.y);
}

struct AUTO_PARAMETERS {
  float sp_Global_mask_ON;
  float2 sp_Mask_A_pan;
  float2 sp_Mask_A_tiling;
  float2 sp_Mask_B_pan;
  float2 sp_Mask_B_tiling;
  float2 sp_Overlay_pan;
  float sp_Overlay_strength;
  float2 sp_Overlay_tile;
  float sp_Pulse_speed;
  float3 sp_colour_END;
  float3 sp_colour_MAIN;
  float3 sp_colour_START;
  float sp_colour_strength;
  float sp_depth_fade_switch;
  float sp_normal_fade_in_out;
  float sp_normal_fade_power;
  float sp_pixel_depth_fade;
  float sp_pixel_fade_by_vertex_alpha;
  float sp_total_alpha_strength;
  float sp_vertex_control_alpha;
  float sp_vertex_oscillation_scale;
  float sp_vertex_x_amp;
  float sp_vertex_x_freq;
  float sp_vertex_y_amp;
  float sp_vertex_y_freq;
  float sp_vertex_z_amp;
  float sp_vertex_z_freq;
  float sp_vfx_mesh_alpha;
};

SamplerState s_xml_sampler : register(s0);
Texture2D<float4> gbuffer_channel_4_texture : register(t0);
Texture2D<float4> t_xml_Global_mask : register(t1);
Texture2D<float4> t_xml_Mask_A : register(t2);
Texture2D<float4> t_xml_Mask_B : register(t3);
Texture2D<float4> t_xml_Overlay : register(t4);
StructuredBuffer<AUTO_PARAMETERS> xml_auto_array_parameters : register(t5);

void main(
    float4 v0 : SV_Position0,
    float3 v1 : TEXCOORD0,
    float4 v2 : TEXCOORD1,
    float4 v3 : TEXCOORD2,
    float4 v4 : TEXCOORD3,
    float4 v5 : TEXCOORD4,
    float3 v6 : TEXCOORD5,
    nointerpolation float4 v7 : TEXCOORD6,
    nointerpolation float4 v8 : TEXCOORD7,
    float4 v9 : TEXCOORD8,
    nointerpolation uint2 v10 : TEXCOORD9,
    nointerpolation float w10 : TEXCOORD10,
    nointerpolation uint x10 : NORMAL1,
    float3 v11 : TEXCOORD11,
    float4 v12 : COLOR1,
    centroid float4 v13 : COLOR2,
    nointerpolation float4 v14 : NORMAL0,
    bool v15 : SV_IsFrontFace,
    out float4 o0 : SV_Target0) {
  const AUTO_PARAMETERS material = xml_auto_array_parameters[v10.x + g_material_offset];

  // Softer where the scene is close behind the line.
  uint2 depth_size;
  gbuffer_channel_4_texture.GetDimensions(depth_size.x, depth_size.y);
  const int2 depth_texel = min(int2(depth_size) - 1, max(int2(floor(v0.xy * g_screen_size.zw * float2(depth_size))), 0));
  const float2 view_uv = (v0.xy - g_viewport_origin + g_vpos_texel_offset) * g_viewport_dimensions.zw;
  const float4 scene = mul(float4(view_uv * float2(2.f, -2.f) + float2(-1.f, 1.f), gbuffer_channel_4_texture.Load(int3(depth_texel, 0)).x, 1.f),
                           inv_view_projection);
  const float depth_fade = saturate(length(scene.xyz / scene.w - v2.xyz) / material.sp_pixel_depth_fade);

  const float facing = dot(normalize(camera_position - v2.xyz), normalize(v4.xyz));
  const float facing_fade = pow(abs(facing), material.sp_normal_fade_power);
  const float edge_fade = pow(abs(1.f - abs(facing)), material.sp_normal_fade_power);
  float3 web = (material.sp_depth_fade_switch * (depth_fade - 1.f) + 1.f) * (material.sp_normal_fade_in_out * (facing_fade - edge_fade) + edge_fade);

  const float2 mask_uv = float2(0.f, v8.z) + v3.xy;
  const float2 mask_b_uv = mask_uv + float2(0.f, 0.5f);
  const float3 mask_b = t_xml_Mask_B.Sample(s_xml_sampler, (time_in_sec * material.sp_Mask_B_pan + mask_b_uv) * material.sp_Mask_B_tiling).xyz;
  const float3 mask_a = t_xml_Mask_A.Sample(s_xml_sampler, (time_in_sec * material.sp_Mask_A_pan + mask_uv) * material.sp_Mask_A_tiling).xyz;
  web *= (mask_a + mask_b) * 0.5f + (mask_a * mask_a + mask_b * mask_b);
  web *= material.sp_total_alpha_strength;
  web = material.sp_vfx_mesh_alpha * (web * (floor(v7.w) * 0.001f) - web) + web;

  float3 color = v13.x * (material.sp_colour_START - material.sp_colour_MAIN) + material.sp_colour_MAIN;
  color = v13.y * (material.sp_colour_END - color) + color;
  const float4 overlay = t_xml_Overlay.Sample(s_xml_sampler, (time_in_sec * material.sp_Overlay_pan + v3.xy) * material.sp_Overlay_tile);
  color = material.sp_colour_strength * color + (overlay.w * (overlay.xyz * material.sp_Overlay_strength - overlay.xyz) + overlay.xyz);
  web *= color * v14.xyz;
  web *= pow(abs(v13.w), material.sp_pixel_fade_by_vertex_alpha);

  const float3 global_mask = t_xml_Global_mask.Sample(s_xml_sampler, (material.sp_Pulse_speed * time_in_sec) * float2(1.f, 0.f) + v3.xy).xyz;
  o0.xyz = max(material.sp_Global_mask_ON * (global_mask * web - web) + web, 0.f);  // the game: 0 to 1
  o0.w = 0.f;
}
