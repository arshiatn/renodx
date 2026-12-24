/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the depth of field makes of a pixel's depth: the game's own split (fx_depthoffield, dofcoc00), here for its pass and for
// dof_layers.cs_5_0.hlsl, which keeps it for the pass behind the upscaler.

struct Focal_info
{
  float focal_depth;
  float focal_width;
  float focal_depth_near;
  float focal_depth_near_max;
  float focal_depth_far;
  float focal_depth_far_max;
};

cbuffer camera : register(b0)
{
  float3 camera_position : packoffset(c0);
  float3 prev_camera_position : packoffset(c1);
  float4x4 view : packoffset(c2);
  float4x4 projection : packoffset(c6);
  float4x4 view_projection : packoffset(c10);
  float4x4 prev_view_projection : packoffset(c14);
  float4x4 inv_view : packoffset(c18);
  float4x4 prev_inv_view : packoffset(c22);
  float4x4 inv_projection : packoffset(c26);
  float4x4 inv_view_projection : packoffset(c30);
  float4 camera_near_far : packoffset(c34);
  float time_in_sec : packoffset(c35);
  float prev_time_in_sec : packoffset(c35.y);
  float real_time_in_sec : packoffset(c35.z);
  float update_time_in_sec : packoffset(c35.w);
  float2 g_inverse_focal_length : packoffset(c36);
  float g_vertical_fov : packoffset(c36.z);
  float g_aspect_ratio : packoffset(c36.w);
  float4 g_screen_size : packoffset(c37);
  float g_vpos_texel_offset : packoffset(c38);
  float4 g_viewport_dimensions : packoffset(c39);
  float2 g_viewport_origin : packoffset(c40);
  float4 g_render_target_dimensions : packoffset(c41);
}

cbuffer Depth_of_field_cb : register(b1)
{
  float g_dof_focal_depth_near : packoffset(c0);
  float g_dof_focal_depth_far : packoffset(c0.y);
  float g_dof_focal_depth_near_max : packoffset(c0.z);
  float g_dof_focal_depth_far_max : packoffset(c0.w);
  float g_dof_bokeh_sprite_radius : packoffset(c1);
  float g_dof_bokeh_threshold : packoffset(c1.y);
  float g_dof_bokeh_hotspot_kernel_radius : packoffset(c1.z);
  float g_dof_bokeh_intensity : packoffset(c1.w);
  float g_dof_background_blur_kernel_radius : packoffset(c2);
  float g_dof_foreground_blur_kernel_radius : packoffset(c2.y);
  float g_dof_foreground_coc_dilation_kernel_radius : packoffset(c2.z);
  float2 g_dof_tilt_shift_angles : packoffset(c3);
  uint g_used_focal_points : packoffset(c3.z);
  float2 g_focal_points[32] : packoffset(c4);
  uint g_focal_cross_radius : packoffset(c35.z);
  float g_focal_depth_moving_average_weight : packoffset(c35.w);
  float g_focal_width_dilation : packoffset(c36);
  bool g_reset_focal_depths : packoffset(c36.y);
  float g_coc_bokeh_extraction_distance_modifier_percent : packoffset(c36.z);
  bool g_using_mboit_depth_buffer : packoffset(c36.w);
  bool g_depth_cutoff : packoffset(c37);
}

Texture2D<float4> t_depth : register(t0);
Texture2D<float2> t_mboit_depth_buffer_srv : register(t2);
RWStructuredBuffer<Focal_info> t_focal_depth : register(u0);  // only read here

float LinearDepth(float2 ndc, float raw)
{
  const float4 position = float4(ndc, raw, 1);
  return dot(position, inv_projection._m02_m12_m22_m32) / dot(position, inv_projection._m03_m13_m23_m33);
}

struct DofSplit
{
  float foreground;    // the foreground's blur size
  float background;    // the background's
  bool is_background;  // the pixel is part of the background's layer
};

// `pixel` of the rendered part (`rect`), whose texture has `image_size`.
DofSplit SplitDepthOfField(int2 pixel, float2 rect, float2 image_size)
{
  const float2 uv = (float2)pixel / rect;
  const float2 ndc = uv * float2(2, -2) + float2(-1, 1);
  float depth = LinearDepth(ndc, t_depth.Load(int3(pixel, 0)).x);
  const float mboit_depth = LinearDepth(ndc, t_mboit_depth_buffer_srv.Load(int3(pixel, 0)).x);
  depth = g_using_mboit_depth_buffer ? min(depth, mboit_depth) : depth;

  // Tilt-shift: centred on the picture (stock: on the full texture), in the full texture's pixels (stock).
  const float2 centered = ((float2)pixel - 0.5f * rect) / rect;
  const float2 tilt = centered * sin(g_dof_tilt_shift_angles.xy) * (0.5f * image_size);
  const float depth_plus = depth + tilt.x + tilt.y;
  const float depth_minus = depth - tilt.x - tilt.y;

  // Blur amount: 1 before near_max / after far_max, 0 inside near..far (stock).
  const Focal_info focal = t_focal_depth[0];
  const float inv_near = 1.f / (focal.focal_depth_near - focal.focal_depth_near_max);
  const float inv_far = 1.f / (focal.focal_depth_far_max - focal.focal_depth_far);
  const float near_t = saturate((depth_minus - focal.focal_depth_near_max) * inv_near);
  const float far_t = saturate((depth_plus - focal.focal_depth_far) * inv_far);
  const float near_coc = 1.f - near_t * near_t * (3.f - 2.f * near_t);
  const float far_coc = far_t * far_t * (3.f - 2.f * far_t);
  float coc = max(near_coc, far_coc);
  if (g_depth_cutoff) coc *= saturate(depth * -0.00249999994 + 1.f);

  // Foreground / in focus / background split (stock).
  const float split_depth = depth * (1.f + g_coc_bokeh_extraction_distance_modifier_percent);
  DofSplit split = {0.f, coc, false};
  if (split_depth < focal.focal_depth_near) {
    split.foreground = coc;
    split.background = 0.f;
  } else if (split_depth < focal.focal_depth_far) {
    split.background = 0.f;
  } else {
    split.is_background = true;
  }
  return split;
}
