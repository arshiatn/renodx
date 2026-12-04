/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// test/tw_ssr_resolve, R-690's G3 (d9_sssr_vs_ffx.md 6): twattila's ssr_resolve.cs on a water view made on the GPU.
// main: one frame of the inputs the reflection draw (ssr00 with ssr_hiz.hlsli) hands the resolve, and its exact frame.
// metrics: the resolve's output against that exact frame, summed per frame (counters below).
// The scene (world metres, y up): water at y 0 everywhere; a backdrop wall (x +-2000, 60 m high, z 400-420) of 4 m
// squares, each its own colour; a red rider box (2 x 2.5 x 1 m at z 100) that moves along x; a ship (30 x 12 x 10 m at
// z 180-190) from frame 40; the sky a gradient. Reflected rays hit them exactly (analytic, [OURS]: the hit an exact
// march finds, also off the screen).

cbuffer g3 : register(b0)
{
  float4 g_camera;   // world position; w: tan(half fov y)
  float4 g_right;    // the camera's right; w: tan(half fov x)
  float4 g_up;       // the camera's up; w: the frame
  float4 g_forward;  // the camera's forward; w: the waves' phase (radians)
  float4 g_view;     // the view's width, height (top-left of the textures); Reflection Rays (0 Every Pixel, 1 Half,
                     // 2 Quarter); white noise sigma (share of the colour, 0: none)
  float4 g_objects;  // the rider's x; the ship's x (-1e9: no ship); the water's gloss; the waves' tilt (radians, 0:
                     // flat)
  float4 g_depth;    // depth = x + y / view z (the game's projection _m22, _m32); z: 1 on the first frame
}

static const uint ID_SKY = 0u;
static const uint ID_BACKDROP = 1u;
static const uint ID_RIDER = 2u;
static const uint ID_SHIP = 3u;
static const uint INFO_WATER = 0x10u;
static const uint INFO_TRACED = 0x20u;

// PCG3D [OFFICIAL: Jarzynski and Olano, "Hash Functions for GPU Rendering", JCGT 2020]: three uniforms in [0, 1).
float3 Hash3(uint3 v)
{
  v = v * 1664525u + 1013904223u;
  v.x += v.y * v.z;
  v.y += v.z * v.x;
  v.z += v.x * v.y;
  v ^= v >> 16u;
  v.x += v.y * v.z;
  v.y += v.z * v.x;
  v.z += v.x * v.y;
  return float3(v) * (1.f / 4294967296.f);
}

void HitBox(float3 origin, float3 direction, float3 low, float3 high, uint id, inout float nearest, inout uint hit_id)
{
  const float3 inverse = 1.f / direction;
  const float3 t0 = (low - origin) * inverse;
  const float3 t1 = (high - origin) * inverse;
  const float t_near = max(max(min(t0.x, t1.x), min(t0.y, t1.y)), min(t0.z, t1.z));
  const float t_far = min(min(max(t0.x, t1.x), max(t0.y, t1.y)), max(t0.z, t1.z));
  if (t_near <= t_far && t_far > 0.f && max(t_near, 0.f) < nearest)
  {
    nearest = max(t_near, 0.f);
    hit_id = id;
  }
}

// The nearest object along the ray (ID_SKY and t 1e9: none).
uint Trace(float3 origin, float3 direction, out float t)
{
  t = 1e9f;
  uint id = ID_SKY;
  HitBox(origin, direction, float3(-2000.f, 0.f, 400.f), float3(2000.f, 60.f, 420.f), ID_BACKDROP, t, id);
  HitBox(origin, direction, float3(g_objects.x - 1.f, 0.f, 100.f), float3(g_objects.x + 1.f, 2.5f, 101.f), ID_RIDER, t,
         id);
  HitBox(origin, direction, float3(g_objects.y - 15.f, 0.f, 180.f), float3(g_objects.y + 15.f, 12.f, 190.f), ID_SHIP,
         t, id);
  return id;
}

float3 Colour(uint id, float3 position, float3 direction)
{
  if (id == ID_SKY) return lerp(float3(0.6f, 0.75f, 0.95f), float3(0.2f, 0.35f, 0.7f), saturate(direction.y));
  if (id == ID_RIDER) return float3(0.8f, 0.1f, 0.1f);
  if (id == ID_SHIP) return (frac(position.y / 3.f) < 0.5f) ? float3(0.9f, 0.85f, 0.7f) : float3(0.35f, 0.2f, 0.1f);
  // The backdrop's front: its squares by x / y only (z is 400 up to rounding there).
  return 0.15f + 0.7f * Hash3(uint3(int2(floor(position.xy / 4.f)) + 4096, 0));
}

// A sum of moving sines, each tilt component's change a frame at most the tilt x the phase's step (tests.cpp).
float3 WaterNormal(float2 xz)
{
  const float2 tilt = g_objects.w * float2(sin(dot(xz, float2(0.9f, 0.35f)) + g_forward.w),
                                           sin(dot(xz, float2(-0.4f, 1.3f)) + g_forward.w));
  return normalize(float3(-tilt.x, 1.f, -tilt.y));
}

// Upward (a reflected ray into the water: just above it, [OURS]).
float3 Upward(float3 direction)
{
  return normalize(float3(direction.x, max(direction.y, 0.001f), direction.z));
}

RWTexture2D<float4> u_reflection : register(u0);  // the draw's target (the resolve's t0)
RWTexture2D<float2> u_hit : register(u1);         // the resolve's t1: distance, confidence (-1 untraced, -2 not drawn)
RWTexture2D<float> u_depth : register(u2);        // the resolve's t2
RWTexture2D<float4> u_truth : register(u3);       // the exact frame: every pixel traced, the jitter's mean, no noise
RWTexture2D<uint> u_info : register(u4);          // the exact frame's id | INFO_WATER | INFO_TRACED
RWTexture2D<unorm float4> u_normal : register(u5);  // the world normal x 0.5 + 0.5 (arm C's G-buffer normal)

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  if (any(float2(pixel) >= g_view.xy))
  {
    u_reflection[pixel] = 0.f;
    u_hit[pixel] = float2(0.f, -2.f);
    u_depth[pixel] = 1.f;
    u_truth[pixel] = 0.f;
    u_info[pixel] = 0u;
    u_normal[pixel] = float4(0.5f, 0.5f, 0.f, 1.f);
    return;
  }
  const float2 ndc = ((float2(pixel) + 0.5f) / g_view.xy * 2.f - 1.f) * float2(1.f, -1.f);
  const float3 direction =
      normalize(g_forward.xyz + g_right.xyz * (ndc.x * g_right.w) + g_up.xyz * (ndc.y * g_camera.w));
  float t;
  const uint id = Trace(g_camera.xyz, direction, t);
  const float water_t = (direction.y < 0.f) ? -g_camera.y / direction.y : 1e9f;
  if (water_t >= t)
  {
    // Not water: the draw leaves it (t1.y -2), the resolve passes it through.
    const float4 colour = float4(Colour(id, g_camera.xyz + direction * t, direction), 1.f);
    u_reflection[pixel] = colour;
    u_truth[pixel] = colour;
    u_hit[pixel] = float2(0.f, -2.f);
    u_depth[pixel] = (id == ID_SKY) ? 1.f : g_depth.x + g_depth.y / (t * dot(direction, g_forward.xyz));
    u_info[pixel] = id;
    u_normal[pixel] = float4(0.5f, 0.5f, 0.f, 1.f);  // facing the camera (0, 0, -1)
    return;
  }
  const float3 surface = g_camera.xyz + direction * water_t;
  u_depth[pixel] = g_depth.x + g_depth.y / (water_t * dot(direction, g_forward.xyz));
  const float3 normal = WaterNormal(surface.xz);
  u_normal[pixel] = float4(normal * 0.5f + 0.5f, 1.f);
  const float3 mirror = reflect(direction, normal);
  // The game's ray (ssr00:205-222): the mirror plus t_jitter at pixel mod 64 (x 2 - 1) x (1 - gloss) x 0.05. The game's
  // t_jitter is not read yet (GB-1): a fixed table here (static, [OURS]).
  const float jitter = (1.f - g_objects.z) * 0.05f;
  const float3 ray = Upward(mirror + (Hash3(uint3(pixel % 64u, 7u)) * 2.f - 1.f) * jitter);
  // The exact frame: the reflection's mean over that jitter's cube (16 samples, [OURS]: what a noise-free glossy
  // reflection shows); its id the mirror's.
  const float3 exact = Upward(mirror);
  float truth_t;
  const uint truth_id = Trace(surface, exact, truth_t);
  float3 truth = 0.f;
  for (uint s = 0u; s < 16u; ++s)
  {
    const float3 sample_ray = Upward(mirror + (Hash3(uint3(pixel, s + 2000u)) * 2.f - 1.f) * jitter);
    float sample_t;
    const uint sample_id = Trace(surface, sample_ray, sample_t);
    truth += Colour(sample_id, surface + sample_ray * sample_t, sample_ray);
  }
  u_truth[pixel] = float4(truth / 16.f, 1.f);
  // Reflection Rays Half / Quarter: the pixels ssr_hiz.hlsli's SsrHierarchical skips (its environment, t1.y -1).
  const uint frame = (uint)g_up.w;
  const uint rays = (uint)g_view.z;
  const bool traced = !((rays == 1u && ((pixel.x + pixel.y + frame) & 1u) != 0u)
                        || (rays == 2u && ((pixel.x & 1u) + 2u * (pixel.y & 1u)) != (frame & 3u)));
  u_info[pixel] = truth_id | INFO_WATER | (traced ? INFO_TRACED : 0u);
  if (!traced)
  {
    u_reflection[pixel] = float4(Colour(ID_SKY, surface, ray), 1.f);
    u_hit[pixel] = float2(0.f, -1.f);
    return;
  }
  float hit_t;
  const uint hit_id = Trace(surface, ray, hit_t);
  float3 colour = Colour(hit_id, surface + ray * hit_t, ray);
  // "+ white noise": sigma x the colour, a per-pixel, per-frame near-Gaussian (three uniforms' sum, variance 1).
  const float3 noise = Hash3(uint3(pixel, frame + 1000u));
  colour *= max(1.f + g_view.w * ((noise.x + noise.y + noise.z) * 2.f - 3.f), 0.f);
  u_reflection[pixel] = float4(colour, 1.f);
  u_hit[pixel] = (hit_id == ID_SKY) ? float2(0.f, 0.f) : float2(hit_t, 1.f);
}

// Counters (u1, raw): per frame QUANTITIES 64-bit sums (low, high uint), errors in 1/2^20: water pixels, their squared
// error (the rgb's mean, at most 8), the squared change from the last frame's result (flicker), pixels the rider left
// 1-16 frames ago (its age, below) and their error, untraced water pixels and their error, the ship's pixels and their
// error, pixels the ship left 1-16 frames ago and their error.
static const uint QUANTITIES = 11;

Texture2D<float4> t_result : register(t0);
Texture2D<float4> t_truth : register(t1);
Texture2D<uint> t_info : register(t2);
Texture2D<float4> t_previous_result : register(t3);
RWTexture2D<uint> u_age : register(u0);  // frames since the reflected rider (bits 0-7) / ship (8-15) was here, <= 255
RWByteAddressBuffer u_counters : register(u1);

groupshared uint sums[QUANTITIES];

uint Error(float3 a, float3 b)
{
  const float3 difference = a - b;
  return (uint)(min(dot(difference, difference) / 3.f, 8.f) * 1048576.f + 0.5f);
}

// A 64-bit add from 32-bit atomics: the carry from the low word's value before the add.
void Add64(uint slot, uint value)
{
  if (value == 0u) return;
  uint before;
  u_counters.InterlockedAdd(slot * 8u, value, before);
  if (before > 0xFFFFFFFFu - value) u_counters.InterlockedAdd(slot * 8u + 4u, 1u);
}

[numthreads(8, 8, 1)]
void metrics(uint2 pixel : SV_DispatchThreadID, uint index : SV_GroupIndex)
{
  if (index < QUANTITIES) sums[index] = 0u;
  GroupMemoryBarrierWithGroupSync();
  if (all(float2(pixel) < g_view.xy))
  {
    const uint info = t_info.Load(int3(pixel, 0));
    const uint id = info & 0xFu;
    const uint age = u_age[pixel];
    const uint rider_age = (id == ID_RIDER) ? 0u : min((age & 0xFFu) + 1u, 255u);
    const uint ship_age = (id == ID_SHIP) ? 0u : min((age >> 8u) + 1u, 255u);
    u_age[pixel] = rider_age | (ship_age << 8u);
    if ((info & INFO_WATER) != 0u)
    {
      const float3 result = t_result.Load(int3(pixel, 0)).rgb;
      const uint error = Error(result, t_truth.Load(int3(pixel, 0)).rgb);
      InterlockedAdd(sums[0], 1u);
      InterlockedAdd(sums[1], error);
      if (g_depth.z == 0.f) InterlockedAdd(sums[2], Error(result, t_previous_result.Load(int3(pixel, 0)).rgb));
      if (rider_age >= 1u && rider_age <= 16u)
      {
        InterlockedAdd(sums[3], 1u);
        InterlockedAdd(sums[4], error);
      }
      if ((info & INFO_TRACED) == 0u)
      {
        InterlockedAdd(sums[5], 1u);
        InterlockedAdd(sums[6], error);
      }
      if (id == ID_SHIP)
      {
        InterlockedAdd(sums[7], 1u);
        InterlockedAdd(sums[8], error);
      }
      if (ship_age >= 1u && ship_age <= 16u)
      {
        InterlockedAdd(sums[9], 1u);
        InterlockedAdd(sums[10], error);
      }
    }
  }
  GroupMemoryBarrierWithGroupSync();
  if (index < QUANTITIES) Add64((uint)g_up.w * QUANTITIES + index, sums[index]);
}
