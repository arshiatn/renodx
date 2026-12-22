/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Shogun 2's other far tree cards in view (rigidtreebillboard_3k vs30_main, 0x4B0E8CE6: drawn in none of the traces) for ray tracing's
// stream output, as rt_capture_tree_billboard: the card turned to the sun and showing the tree from there, in clip space with the draw's
// camera, its UV at TEXCOORD1. Its atlas has g_num_billboard_faces views in a row (rt_capture_cascade_far_tree_3k): the nearer one,
// picked by the sun's way to the tree in place of the camera's.
// t0: rt_sun, its first texel the direction toward the sun.
cbuffer camera_VS_PS : register(b0)
{
  float4x4 view_projection : packoffset(c10);
}

cbuffer tree_billboard_constants : register(b1)
{
  float g_num_billboard_faces : packoffset(c1.w);
}

Texture2D<float4> t_rt_sun : register(t0);

void main(
  float4 v0 : POSITION0,
  float2 v1 : TEXCOORD0,
  float4 v2 : TEXCOORD1,
  float4 v3 : TEXCOORD2,
  out float4 position : SV_Position0,
  out float2 uv : TEXCOORD1)
{
  const float3 toward_sun = t_rt_sun.Load(int3(0, 0, 0)).xyz;
  const float across = length(toward_sun.xz);
  const float2 from_tree = (across > 1.0002044e-3f) ? toward_sun.xz / across : float2(0.f, 1.f);

  // The game's card (its right vector from the view; here from the sun's direction), scaled by v3.w at v2.xyz.
  const float3 right = float3(from_tree.y, 0.f, -from_tree.x);
  const float3 world = (((right * v0.x) + float3(0.f, v0.y, 0.f)) * v3.w) + v2.xyz;

  // The game's view: the turn from the tree's facing to the way to the camera (here the sun), a share of a full turn x the faces.
  const float2 to_camera = from_tree.yx;
  const float2 facing = normalize(v3.xz);
  const float cosine = dot(facing.yx, to_camera);
  const float turn = ((facing.x * to_camera.x) - (facing.y * to_camera.y) < 0.f) ? acos(cosine) : (6.28318548f - acos(cosine));
  const float views = frac(0.159154937f * turn) * g_num_billboard_faces;
  const float nearer = fmod(floor(views) + ((frac(views) > 0.5f) ? 1.f : 0.f), g_num_billboard_faces);
  uv = float2((v1.x + nearer) / g_num_billboard_faces, v1.y);

  // A card the game has faded out (v2.w 0: its pixel shader discards all of it): a NaN, which DXR skips.
  position = (v2.w > 0.f) ? mul(float4(world, 1.f), view_projection) : asfloat(0x7FC00000u).xxxx;
}
