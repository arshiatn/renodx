/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// test/tw_sssr_hits, R-690's G1 / G2 (design plan_1117\designs\d9_sssr_vs_ffx.md 5.1 A2): the analytic scenes, ray cast
// on the GPU (tests.cpp has the same scenes in double precision for its 512-pixel cross-check). World: y up, metres.
// Kind 0, the old scene (tests.cpp before R-690): the camera at the origin looking along +z, a ground at y -1.5, a wall
// (z 40, x -30..30, up to y 6) and a box (x 2..5, z 12..15, up to y 0.5).
// Kind 1, a Total War view: water at y 0 out to z 150; shore ground at y 0 to z 300, rising 5 degrees to z 1000 (a
// hill), then sky; buildings 10 x 8 x 10 m at z 200 and 400; soldiers 0.6 x 1.8 x 0.5 m in rows of 16 at z 60 and 120
// (in the shallows) and 250 (on the shore); poles 0.2 x 6 x 0.2 m at z 50, 100, 200; a ship 20 x 6 x 5 m at z 80.
#ifndef TEST_TW_SSSR_HITS_G1_SCENE_HLSLI_
#define TEST_TW_SSSR_HITS_G1_SCENE_HLSLI_

cbuffer g1 : register(b0)
{
  float4 g_projection;  // tan(half fov x), tan(half fov y), A, B: depth = A + B / view z (0 near, 1 far)
  float2 g_view_size;   // the view's pixels (50 % render scale: the top-left of the textures)
  uint g_kind;          // 0 the old scene, 1 the Total War view
  uint g_cap;           // the march's most steps
  float4 g_camera;      // world position, pitch down (radians)
}

// The march's world: this many units a metre (g1_march.cs's P3; the scenes stay in metres), the same depth values.
#ifndef G1_UNITS
#define G1_UNITS 1.f
#endif

static const uint ID_SKY = 0;
static const uint ID_WATER = 1;  // the reflecting surface (kind 0: the ground)
static const uint ID_GROUND = 2;
static const uint ID_BUILDING = 3;
static const uint ID_SOLDIER = 4;
static const uint ID_POLE = 5;
static const uint ID_SHIP = 6;
static const float HILL_SLOPE = 0.08748866f;  // tan(5 degrees)

// The nearest hit so far along a ray: its t, id and world normal.
struct Nearest
{
  float t;
  uint id;
  float3 normal;
};

void HitBox(float3 origin, float3 direction, float3 low, float3 high, uint id, inout Nearest nearest)
{
  const float3 t0 = (low - origin) / direction;
  const float3 t1 = (high - origin) / direction;
  const float3 t_near = min(t0, t1);
  const float enter = max(max(t_near.x, t_near.y), t_near.z);
  const float leave = min(min(max(t0.x, t1.x), max(t0.y, t1.y)), max(t0.z, t1.z));
  if (enter > leave || enter <= 1e-3f || enter >= nearest.t) return;
  nearest.t = enter;
  nearest.id = id;
  nearest.normal = (enter == t_near.x) ? float3(-sign(direction.x), 0.f, 0.f)
                 : (enter == t_near.y) ? float3(0.f, -sign(direction.y), 0.f)
                                       : float3(0.f, 0.f, -sign(direction.z));
}

// The first hit of the world ray `origin` + t `direction` (t > 1e-3).
Nearest TraceScene(float3 origin, float3 direction)
{
  Nearest nearest;
  nearest.t = 1e30f;
  nearest.id = ID_SKY;
  nearest.normal = 0.f;
  if (g_kind == 0)
  {
    if (direction.y < 0.f)
    {
      nearest.t = (-1.5f - origin.y) / direction.y;
      nearest.id = ID_WATER;
      nearest.normal = float3(0.f, 1.f, 0.f);
    }
    HitBox(origin, direction, float3(-30.f, -1.5f, 40.f), float3(30.f, 6.f, 40.5f), ID_BUILDING, nearest);
    HitBox(origin, direction, float3(2.f, -1.5f, 12.f), float3(5.f, 0.5f, 15.f), ID_SHIP, nearest);
    return nearest;
  }
  // Water and the flat shore (y 0, z <= 300).
  if (direction.y < 0.f)
  {
    const float t = -origin.y / direction.y;
    const float z = origin.z + t * direction.z;
    if (t > 1e-3f && z <= 300.f)
    {
      nearest.t = t;
      nearest.id = (z < 150.f) ? ID_WATER : ID_GROUND;
      nearest.normal = float3(0.f, 1.f, 0.f);
    }
  }
  // The hill: y = (z - 300) tan(5 degrees), z 300..1000.
  {
    const float t = (HILL_SLOPE * (origin.z - 300.f) - origin.y) / (direction.y - HILL_SLOPE * direction.z);
    const float z = origin.z + t * direction.z;
    if (t > 1e-3f && t < nearest.t && z >= 300.f && z <= 1000.f)
    {
      nearest.t = t;
      nearest.id = ID_GROUND;
      nearest.normal = normalize(float3(0.f, 1.f, -HILL_SLOPE));
    }
  }
  HitBox(origin, direction, float3(-30.f, -1.f, 195.f), float3(-20.f, 8.f, 205.f), ID_BUILDING, nearest);
  HitBox(origin, direction, float3(20.f, -1.f, 195.f), float3(30.f, 8.f, 205.f), ID_BUILDING, nearest);
  HitBox(origin, direction, float3(-5.f, 7.749f, 395.f), float3(5.f, 16.749f, 405.f), ID_BUILDING, nearest);
  [loop]
  for (uint row = 0; row < 3; ++row)
  {
    const float z = (row == 0) ? 60.f : (row == 1) ? 120.f : 250.f;
    [loop]
    for (uint column = 0; column < 16; ++column)
    {
      const float x = -9.f + 1.2f * column;
      HitBox(origin, direction, float3(x - 0.3f, 0.f, z - 0.25f), float3(x + 0.3f, 1.8f, z + 0.25f), ID_SOLDIER,
             nearest);
    }
  }
  HitBox(origin, direction, float3(2.9f, 0.f, 49.9f), float3(3.1f, 6.f, 50.1f), ID_POLE, nearest);
  HitBox(origin, direction, float3(-6.1f, 0.f, 99.9f), float3(-5.9f, 6.f, 100.1f), ID_POLE, nearest);
  HitBox(origin, direction, float3(7.9f, 0.f, 199.9f), float3(8.1f, 6.f, 200.1f), ID_POLE, nearest);
  HitBox(origin, direction, float3(-25.f, 0.f, 77.5f), float3(-5.f, 6.f, 82.5f), ID_SHIP, nearest);
  return nearest;
}

// A view-space vector in the world and back: the camera pitched down by g_camera.w (up (0, cos, sin), forward (0, -sin,
// cos)).
float3 ViewToWorld(float3 view)
{
  const float s = sin(g_camera.w);
  const float c = cos(g_camera.w);
  return float3(view.x, view.y * c - view.z * s, view.y * s + view.z * c);
}

float3 WorldToView(float3 world)
{
  const float s = sin(g_camera.w);
  const float c = cos(g_camera.w);
  return float3(world.x, world.y * c + world.z * s, -world.y * s + world.z * c);
}

// The view-space direction through a view uv (0..1, y down).
float3 ViewRay(float2 uv)
{
  return float3((uv.x * 2.f - 1.f) * g_projection.x, (1.f - uv.y * 2.f) * g_projection.y, 1.f);
}

// A view-space point's (in G1_UNITS) screen position: uv and depth.
float3 ViewToScreen(float3 view)
{
  return float3(0.5f + 0.5f * view.x / (view.z * g_projection.x), 0.5f - 0.5f * view.y / (view.z * g_projection.y),
                g_projection.z + (g_projection.w * G1_UNITS) / view.z);
}

#endif  // TEST_TW_SSSR_HITS_G1_SCENE_HLSLI_
