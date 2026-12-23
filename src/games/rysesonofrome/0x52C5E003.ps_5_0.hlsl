/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Contact shadows (contact_shadows.hpp): Bend Studio's screen-space shadows toward the sun (t5, the shadow where something
// covers the pixel: twattila/bend_sss_gpu.hlsli), at their strength. Max-blended into the sun's shadow mask slice before the
// tiled lighting (cs 0x897232B5) reads it (1 = shadow), in the sun's channels only.
// With ray tracing (t2 bound: the traced sun's visibility, ray_tracing.hpp) its shadow too, the darker; so the clouds' (t4
// bound: Rays Replace Shadow Maps, KeepClouds), which no ray meets. Its ambient
// visibility (t3 bound) goes into the second target, the tiled lighting's directional occlusion (t5), into its w (alpha
// written only), which it reads as 1 - w x SSDOParams.z: added where ssdo00 left the game's SSDO amount out (the rays'
// amount in its place, the terrain's large-scale one kept), else max-blended (the darker of the two).
// Its constants are the tiled lighting's own (b0) and the addon's (b1).
cbuffer PerBatch : register(b0) {
  float4 frustum_top_left;     // the far plane's corners from the camera (world)
  float4 frustum_bottom_left;
  float4 camera_position;
  float4 projection_parameters;
  float4 toward_sun;
  float4 ssdo_parameters;
  float4 frustum_top_right;
  float4 screen_size;          // width, height, 1 / width, 1 / height
};

cbuffer ContactShadows : register(b1) {
  float strength;  // 0-1
  float3 padding;
};

Texture2D<float> depth_texture : register(t0);  // linear depth / far
Buffer<uint> sun : register(t1);                // shadow mask slice, channels (0x52C5E001)
Texture2D<float> traced_sun : register(t2);     // the ray-traced sun's visibility (1 lit; unbound: none)
Texture2D<float> traced_ambient : register(t3); // the ray-traced ambient visibility (1 open; unbound: none)
Texture2D<float4> clouds : register(t4);        // the clouds' shadow alone, in the mask channel the game drew it to (unbound: 0)
Texture2D<float> contact : register(t5);        // Bend's shadow of the sun (1 in shadow; unbound: 0)

void main(float4 position : SV_Position, out float4 shadow_mask : SV_Target0, out float4 occlusion : SV_Target1) {
  shadow_mask = 0.f;
  occlusion = 0.f;
  const uint2 pixel = uint2(position.xy);
  uint ambient_width, ambient_height;
  traced_ambient.GetDimensions(ambient_width, ambient_height);
  // [OURS: in the units of the game's SSDO amount, so that its lighting's 1 - z x amount gives the rays' visibility.]
  if (ambient_width != 0u && ssdo_parameters.z > 0.f) occlusion.a = (1.f - traced_ambient.Load(int3(pixel, 0))) / ssdo_parameters.z;
  const uint channels = sun[1];
  // Only slice 0's target is bound: a sun elsewhere (or none) gets nothing.
  if (sun[0] != 0u || channels == 0u) return;
  if (!(depth_texture.Load(int3(pixel, 0)) < 0.999f)) return;
  float value = contact.Load(int3(pixel, 0)) * strength;
  uint traced_width, traced_height;
  traced_sun.GetDimensions(traced_width, traced_height);
  if (traced_width != 0u) value = max(value, 1.f - traced_sun.Load(int3(pixel, 0)));
  const float4 cloud = clouds.Load(int3(pixel, 0));
  value = max(value, max(max(cloud.r, cloud.g), max(cloud.b, cloud.a)));
  shadow_mask = float4((channels & 1u) ? value : 0.f, (channels & 2u) ? value : 0.f, (channels & 4u) ? value : 0.f,
                (channels & 8u) ? value : 0.f);
}
