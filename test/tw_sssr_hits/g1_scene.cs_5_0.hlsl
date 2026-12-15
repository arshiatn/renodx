/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// test/tw_sssr_hits, R-690's G1 / G2: the scene (g1_scene.hlsli) at each view pixel's centre.
// main: the depth (u0, 1 = sky and outside the view), the view-space normal (u1), the object id (u2).
// reference: for each reflecting pixel (water) the exact first hit of its mirror ray (u0: the hit's pixel, its distance
// from the camera, the ray's t; u1: id | 0x100 when visible (below) | 0x200 reflecting; 0 for other pixels). Reads
// main's id (t0).
#include "./g1_scene.hlsli"

// The primary hit at a view pixel's centre, in the world.
Nearest Primary(uint2 pixel, out float3 world_direction)
{
  world_direction = ViewToWorld(ViewRay((float2(pixel) + 0.5f) / g_view_size));
  return TraceScene(g_camera.xyz, world_direction);
}

RWTexture2D<float> u_depth : register(u0);
RWTexture2D<float4> u_normal : register(u1);
RWTexture2D<uint> u_id : register(u2);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  uint width, height;
  u_depth.GetDimensions(width, height);
  if (any(pixel >= uint2(width, height))) return;
  if (any(float2(pixel) >= g_view_size))
  {
    u_depth[pixel] = 1.f;
    u_normal[pixel] = 0.f;
    u_id[pixel] = ID_SKY;
    return;
  }
  float3 direction;
  const Nearest nearest = Primary(pixel, direction);
  // View z of the hit: the view ray's z is 1, so t (along the unnormalized ray) is the view z.
  u_depth[pixel] = (nearest.id == ID_SKY) ? 1.f : g_projection.z + g_projection.w / nearest.t;
  u_normal[pixel] = float4(WorldToView(nearest.normal), 0.f);
  u_id[pixel] = nearest.id;
}

Texture2D<uint> t_id : register(t0);
RWTexture2D<float4> u_reference : register(u0);
RWTexture2D<uint> u_reference_id : register(u1);

[numthreads(8, 8, 1)]
void reference(uint2 pixel : SV_DispatchThreadID)
{
  if (any(float2(pixel) >= g_view_size)) return;
  u_reference[pixel] = 0.f;
  u_reference_id[pixel] = 0u;
  float3 direction;
  const Nearest primary = Primary(pixel, direction);
  if (primary.id != ID_WATER) return;
  const float3 surface = g_camera.xyz + direction * primary.t;
  const float3 mirror = reflect(normalize(direction), primary.normal);
  const Nearest hit = TraceScene(surface, mirror);
  if (hit.id == ID_SKY)
  {
    u_reference_id[pixel] = 0x200u;
    return;
  }
  const float3 hit_world = surface + mirror * hit.t;
  const float distance = length(hit_world - g_camera.xyz);
  const float3 view = WorldToView(hit_world - g_camera.xyz);
  const float2 hit_pixel = ViewToScreen(view).xy * g_view_size;
  // Visible: the camera's ray through the hit's exact screen point reaches it (same object, within 0.1 % of its
  // distance) and the hit's pixel shows that object. [OURS: the design's 0.1 % against the pixel's own depth would
  // hide far grazing ground, which moves more than 0.1 % across half a pixel (12.8 m a texel at 1000 m, camera 10 m)]
  bool visible = view.z > 0.f && all(hit_pixel >= 0.f) && all(hit_pixel < g_view_size);
  if (visible)
  {
    const float3 seen_direction = ViewToWorld(ViewRay(hit_pixel / g_view_size));
    const Nearest seen = TraceScene(g_camera.xyz, seen_direction);
    visible = seen.id == hit.id && abs(length(seen_direction * seen.t) - distance) <= 0.001f * distance
              && t_id.Load(int3(hit_pixel, 0)) == hit.id;
  }
  u_reference[pixel] = float4(hit_pixel, distance, hit.t);
  u_reference_id[pixel] = hit.id | (visible ? 0x100u : 0u) | 0x200u;
}
