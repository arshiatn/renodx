/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Contact shadows (contact_shadows.hpp): Bend Studio's dispatch list (talesofarise_dlss/bend_dispatch_setup.hlsli) for the
// tiled lighting's own camera and sun (its b0). The camera is there as the far plane's corners: the sun's place on that plane
// (its direction taken to the plane) is its place on the screen.
#include "../talesofarise_dlss/bend_dispatch_setup.hlsli"
#include "./contact_depth.hlsli"

cbuffer PerBatch : register(b0) {
  float4 frustum_top_left;  // the far plane's corners from the camera (world)
  float4 frustum_bottom_left;
  float4 camera_position;
  float4 projection_parameters;
  float4 toward_sun;
  float4 ssdo_parameters;
  float4 frustum_top_right;
  float4 screen_size;  // width, height, 1 / width, 1 / height
};

Buffer<uint> sun : register(t0);  // shadow mask slice, channels (0x52C5E001)

[numthreads(1, 1, 1)]
void main() {
  const float3 across = frustum_top_right.xyz - frustum_top_left.xyz;
  const float3 down = frustum_bottom_left.xyz - frustum_top_left.xyz;
  // The camera's forward axis (the far plane's normal, away from the camera).
  float3 forward = normalize(cross(down, across));
  if (dot(forward, frustum_top_left.xyz) < 0.f) {
    forward = -forward;
  }
  // No sun in the mask's slice 0: 0x52C5E003 reads no shadow, so none is made.
  const bool listed = sun[0] == 0u && sun[1] != 0u && dot(toward_sun.xyz, toward_sun.xyz) > 0.f;
  const float3 light = listed ? normalize(toward_sun.xyz) : forward;
  // Clip space, w the share along the forward axis (0 or less: a sun beside or behind the camera).
  const float along = dot(light, forward);
  const float3 on_far = light * dot(frustum_top_left.xyz, forward) - frustum_top_left.xyz * along;  // x w
  const float4 light_projection = float4(2.f * dot(on_far, across) / dot(across, across) - along,
                                         along - 2.f * dot(on_far, down) / dot(down, down), 0.f, along);
  WriteBendDispatchList(int2(screen_size.xy), light_projection, CONTACT_DEPTH_AT_INFINITY, listed);
}
