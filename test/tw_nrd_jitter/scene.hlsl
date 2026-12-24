/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's picture: a wall with merlons, thin poles, a hanging slab and a ball on flat ground in the sun, drawn as the
// game draws it: each pixel shows the point `drawn_jitter` (over the picture, x right, y down) beside its middle's. What the
// helper's fronts hand NRD (rt_nrd_front.hlsl: view depth, normal, SIGMA's penumbra and translucency, REBLUR's compressed hit
// distance), one ray a pixel each, and the motion without the jitter; with `truth` the same two signals' mean over `rays`
// rays from the same points instead.
#include "NRD.hlsli"

cbuffer View : register(b0) {
  float4 right;       // w: clip x per view x over depth
  float4 up;          // w: clip y per view y over depth
  float4 forward;
  float4 eye;         // w: the tan of the sun's angular radius
  float4 toward_sun;
  float4 now_rows[4];   // clip = dot(position, row), without the jitter
  float4 last_rows[4];  // last frame's
  float2 drawn_jitter;
  uint2 size;
  uint frame;
  uint seed;
  uint rays;  // a square number with `truth`
  uint truth;
  float3 walker;       // the middle of a soldier who walks along x before the wall
  float walker_step;   // metres since last frame; 0: nobody walks
  uint materials;      // the walker is 3 and the wall and the ground, a sail and grass, 2 (material_id.hpp); else everything is 0
};

RWTexture2D<float> sun_view_z : register(u0);
RWTexture2D<unorm float4> sun_normal_roughness : register(u1);
RWTexture2D<float> penumbra : register(u2);
RWTexture2D<unorm float4> translucency : register(u3);
RWTexture2D<float> ambient_view_z : register(u4);
RWTexture2D<unorm float4> ambient_normal_roughness : register(u5);
RWTexture2D<float> ambient_signal : register(u6);
RWTexture2D<float2> motion : register(u7);
RWTexture2D<float2> expected : register(u8);  // the sun's open share, half the mean compressed hit distance; -1: the sky

static const float SKY_VIEW_Z = 1.0e7f;
static const float PI = 3.14159265f;
static const uint BOXES = 32u;
static const float4 BALL = float4(3.2f, 1.5f, 8.5f, 1.5f);
static const float NONE = 1.0e6f;
static uint met = 0u;  // Nearest's: the box, BOXES the walker, past it the ball and the ground

void BoxOf(uint index, out float3 middle, out float3 half_size) {
  if (index == BOXES) {
    middle = walker;
    half_size = float3(0.3f, 0.9f, 0.15f);
  } else if (index == 0u) {  // the wall
    middle = float3(0.f, 2.5f, 14.f);
    half_size = float3(16.f, 2.5f, 0.6f);
  } else if (index == 1u) {  // the slab
    middle = float3(-6.f, 8.f, 9.f);
    half_size = float3(2.2f, 0.1f, 1.6f);
  } else if (index < 14u) {  // merlons
    middle = float3(-15.f + 2.5f * (index - 2u), 5.5f, 14.f);
    half_size = float3(0.7f, 0.5f, 0.6f);
  } else if (index < 23u) {  // poles
    const uint pole = index - 14u;
    const float height = 2.f + 1.1f * ((pole * 5u) % 4u);
    middle = float3(-10.f + 2.4f * pole, height, 4.f + 2.1f * (pole % 4u));
    half_size = float3(0.04f + 0.03f * (pole % 3u), height, 0.04f + 0.03f * (pole % 3u));
  } else {  // a bar on each
    const uint pole = index - 23u;
    const float height = 2.f + 1.1f * ((pole * 5u) % 4u);
    middle = float3(-10.f + 2.4f * pole, height * 1.6f, 4.f + 2.1f * (pole % 4u));
    half_size = float3(0.6f, 0.05f, 0.03f);
  }
}

// The nearest hit's distance (NONE: nothing) and its normal.
float Nearest(float3 origin, float3 direction, out float3 normal) {
  float nearest = NONE;
  normal = 0.f;
  if (direction.y < 0.f && origin.y > 0.f) {
    nearest = -origin.y / direction.y;
    normal = float3(0.f, 1.f, 0.f);
    met = BOXES + 1u;
  }
  const float3 to_ball = origin - BALL.xyz;
  const float along = dot(to_ball, direction);
  const float inside = along * along - dot(to_ball, to_ball) + BALL.w * BALL.w;
  if (inside > 0.f) {
    const float distance = -along - sqrt(inside);
    if (distance > 0.f && distance < nearest) {
      nearest = distance;
      normal = normalize(to_ball + direction * distance);
      met = BOXES + 2u;
    }
  }
  const float3 inverse = 1.f / select(abs(direction) < 1e-7f, 1e-7f, direction);
  [loop]
  for (uint index = 0u; index < BOXES + ((walker_step > 0.f) ? 1u : 0u); ++index) {
    float3 middle;
    float3 half_size;
    BoxOf(index, middle, half_size);
    const float3 near_far = (middle - origin) * inverse;
    const float3 reach = abs(half_size * inverse);
    const float3 enters = near_far - reach;
    const float3 leaves = near_far + reach;
    const float enter = max(enters.x, max(enters.y, enters.z));
    if (enter > 0.f && enter < nearest && enter < min(leaves.x, min(leaves.y, leaves.z))) {
      nearest = enter;
      normal = -sign(direction) * float3(enters >= enter);
      met = index;
    }
  }
  return nearest;
}

float GradientNoise(float2 pixel) { return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f)))); }

uint Hash(uint value) {
  value = value * 747796405u + 2891336453u;
  value = ((value >> ((value >> 28u) + 4u)) ^ value) * 277803737u;
  return (value >> 22u) ^ value;
}

// The basis around `axis`.
void Around(float3 axis, out float3 across, out float3 beside) {
  across = normalize(cross((abs(axis.y) < 0.9f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f), axis));
  beside = cross(axis, across);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= size)) return;
  const float2 uv = (float2(id.xy) + 0.5f) / float2(size) - drawn_jitter;
  const float2 clip = float2(uv.x * 2.f - 1.f, 1.f - uv.y * 2.f);
  const float3 ray = forward.xyz + right.xyz * (clip.x / right.w) + up.xyz * (clip.y / up.w);  // a view depth of 1
  float3 normal;
  const float distance = Nearest(eye.xyz, normalize(ray), normal);
  const float depth = distance / length(ray);
  const bool walks = met == BOXES;
  const float material = (materials == 0u) ? 0.f : (walks ? 3.f : ((met == 0u || met == BOXES + 1u) ? 2.f : 0.f));
  if (distance >= NONE || depth > 400.f) {
    if (truth != 0u) {
      expected[id.xy] = -1.f;
      return;
    }
    const float4 sky = NRD_FrontEnd_PackNormalAndRoughness(float3(0.f, 1.f, 0.f), 1.f, 0.f);
    sun_view_z[id.xy] = SKY_VIEW_Z;
    sun_normal_roughness[id.xy] = sky;
    penumbra[id.xy] = NRD_FP16_MAX;
    translucency[id.xy] = 1.f;
    ambient_view_z[id.xy] = SKY_VIEW_Z;
    ambient_normal_roughness[id.xy] = sky;
    ambient_signal[id.xy] = 0.f;
    motion[id.xy] = 0.f;
    return;
  }
  const float3 position = eye.xyz + ray * depth;
  const float3 start = position + normal * 1.0e-3f;
  const uint count = (truth != 0u) ? rays : 1u;
  const uint side = (uint)round(sqrt((float)count));
  float3 across;
  float3 beside;
  Around(toward_sun.xyz, across, beside);
  float3 tangent;
  float3 bitangent;
  Around(normal, tangent, bitangent);
  const float reach = 3.f + 0.1f * depth;
  float open = 0.f;
  float hit_share = 0.f;
  float blocker = 0.f;
  const bool facing = dot(normal, toward_sun.xyz) > 0.f;
  [loop]
  for (uint index = 0u; index < count; ++index) {
    const uint random = Hash(id.x + Hash(id.y + Hash(index + Hash(frame + (seed + truth * 16u) * 977u))));
    const float2 white = float2(random & 0xFFFFu, random >> 16u) / 65536.f;
    float2 disk = float2(frac(GradientNoise(float2(id.xy) + 37.f * seed) + 0.61803399f * frame),
                         frac(GradientNoise(float2(id.yx) * 1.7f + 11.f + 37.f * seed) + 0.75487767f * frame));
    float2 lobe = white;
    if (truth != 0u) {
      const float2 cell = float2(index % side, index / side);
      disk = (cell + white) / (float)side;
      lobe = (cell + white.yx) / (float)side;
    }
    float3 unused;
    if (facing) {
      const float2 spot = sqrt(disk.x) * float2(cos(2.f * PI * disk.y), sin(2.f * PI * disk.y)) * eye.w;
      const float met = Nearest(start, normalize(toward_sun.xyz + across * spot.x + beside * spot.y), unused);
      if (met >= NONE) {
        open += 1.f;
      } else {
        blocker = met;
      }
    }
    const float3 direction = normalize(tangent * (sqrt(lobe.x) * cos(2.f * PI * lobe.y)) + bitangent * (sqrt(lobe.x) * sin(2.f * PI * lobe.y))
                                       + normal * sqrt(1.f - lobe.x));
    const float hit = Nearest(start, direction, unused);
    hit_share += hit / (hit + reach);
  }
  if (truth != 0u) {
    expected[id.xy] = float2(open, hit_share) / (float)count + float2(walks ? 4.f : 0.f, 0.f);
    return;
  }
  const float4 packed = NRD_FrontEnd_PackNormalAndRoughness(normal, 1.f, material);
  const float occluder = (open > 0.f) ? NRD_FP16_MAX : blocker;
  sun_view_z[id.xy] = depth;
  sun_normal_roughness[id.xy] = packed;
  penumbra[id.xy] = SIGMA_FrontEnd_PackPenumbra(occluder, eye.w);
  translucency[id.xy] = SIGMA_FrontEnd_PackTranslucency(occluder, open);
  ambient_view_z[id.xy] = depth;
  ambient_normal_roughness[id.xy] = packed;
  ambient_signal[id.xy] = 2.f * hit_share;
  const float4 shown = float4(position, 1.f);
  const float3 now = float3(dot(shown, now_rows[0]), dot(shown, now_rows[1]), dot(shown, now_rows[3]));
  const float4 before = shown - float4(walks ? walker_step : 0.f, 0.f, 0.f, 0.f);
  const float3 last = float3(dot(before, last_rows[0]), dot(before, last_rows[1]), dot(before, last_rows[3]));
  motion[id.xy] = (last.xy / last.z - now.xy / now.z) * float2(0.5f, -0.5f) * float2(size);
}
