/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The picture both sides denoise (scene.hpp): a floor of bright and dark tiles, walls, thin poles, a bright ball and a walker,
// one white noise ray a pixel, packed as NRD's front ends say. Compiled once by fxc, run by D3D11 and by D3D12.
#include "NRD.hlsli"

cbuffer Scene : register(b0) {
  float4 right;  // w: clip x per view x over depth
  float4 up;
  float4 forward;
  float4 eye;
  float4 last_rows[3];  // last frame's clip x, y, w of a world place, without the jitter
  float2 drawn_jitter;  // over the rect, x right, y down
  uint2 rect;
  uint2 textures;
  uint frame;
  uint signal;  // 0: diffuse SH, 1: specular, 2: specular SH
  float walker;
  float walker_step;
  uint screen_motion;
  float fill;  // the signal beside the rect
  float walker_z;
  float walker_z_step;
  float depth_sign;
  float world_motion;
};

RWTexture2D<float> view_z : register(u0);
RWTexture2D<unorm float4> normal_roughness : register(u1);
RWTexture2D<float4> motion : register(u2);
RWTexture2D<float4> signal_0 : register(u3);
RWTexture2D<float4> signal_1 : register(u4);

static const float NONE = 1.0e6f;
static const float ROUGHNESS = 0.3f;
static const float3 HIT_PARAMETERS = float3(3.f, 0.1f, 20.f);  // nrd_settings.hpp, a metre a unit
static const uint BOXES = 12u;
static const float4 BALL = float4(2.6f, 1.2f, 7.5f, 1.2f);

void BoxOf(uint index, out float3 middle, out float3 half_size) {
  if (index == 0u) {
    middle = float3(0.f, 2.5f, 13.f);
    half_size = float3(14.f, 2.5f, 0.5f);
  } else if (index == 1u) {
    middle = float3(-7.f, 1.5f, 7.f);
    half_size = float3(0.4f, 1.5f, 5.f);
  } else if (index < BOXES) {
    middle = float3(-5.f + 1.3f * (index - 2u), 1.6f, 5.f + 1.4f * (index % 4u));
    half_size = float3(0.05f, 1.6f, 0.05f);
  } else {
    middle = float3(walker, 0.9f, walker_z);
    half_size = float3(0.3f, 0.9f, 0.2f);
  }
}

// The nearest hit's distance (NONE: the sky), its normal and what it hit: 0 the floor, 1 the ball, 2 on the boxes.
float Nearest(float3 origin, float3 direction, out float3 normal, out uint met) {
  float nearest = NONE;
  normal = 0.f;
  met = 0u;
  if (direction.y < -1e-6f) {
    nearest = -origin.y / direction.y;
    normal = float3(0.f, 1.f, 0.f);
  }
  const float3 to_ball = origin - BALL.xyz;
  const float along = dot(to_ball, direction);
  const float inside = along * along - dot(to_ball, to_ball) + BALL.w * BALL.w;
  if (inside > 0.f) {
    const float distance = -along - sqrt(inside);
    if (distance > 0.f && distance < nearest) {
      nearest = distance;
      normal = normalize(to_ball + direction * distance);
      met = 1u;
    }
  }
  const float3 inverse = 1.f / (abs(direction) < 1e-7f ? 1e-7f : direction);
  [loop]
  for (uint index = 0u; index <= BOXES; ++index) {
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
      normal = -sign(direction) * (enters >= enter ? 1.f : 0.f);
      met = 2u + index;
    }
  }
  return nearest;
}

uint Hash(uint value) {
  value = value * 747796405u + 2891336453u;
  value = ((value >> ((value >> 28u) + 4u)) ^ value) * 277803737u;
  return (value >> 22u) ^ value;
}

float3 LightFrom(float3 place, uint met, bool sky) {
  if (sky) return float3(0.35f, 0.5f, 0.8f);
  if (met == 1u) return float3(4.f, 2.6f, 1.2f);
  if (met == 0u) return (((uint)(floor(place.x * 0.5f) + floor(place.z * 0.5f) + 1000.f) & 1u) != 0u) ? float3(1.1f, 1.f, 0.9f) : float3(0.08f, 0.1f, 0.07f);
  return 0.25f + 0.2f * float3(met & 1u, (met >> 1u) & 1u, (met >> 2u) & 1u);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= textures)) return;
  const float4 beside = NRD_FrontEnd_PackNormalAndRoughness(float3(0.f, 1.f, 0.f), 1.f, 0.f);
  if (any(id.xy >= rect)) {
    view_z[id.xy] = 5.f;
    normal_roughness[id.xy] = beside;
    motion[id.xy] = 0.f;
    signal_0[id.xy] = fill;
    signal_1[id.xy] = fill;
    return;
  }
  const float2 uv = (float2(id.xy) + 0.5f) / float2(rect) - drawn_jitter;
  const float2 clip = float2(uv.x * 2.f - 1.f, 1.f - uv.y * 2.f);
  const float3 ray = forward.xyz + right.xyz * (clip.x / right.w) + up.xyz * (clip.y / up.w);  // a view depth of 1
  const float3 look = normalize(ray);
  float3 normal;
  uint met;
  const float depth = Nearest(eye.xyz, look, normal, met) / length(ray);
  if (depth > 300.f) {
    view_z[id.xy] = 1.0e7f;
    normal_roughness[id.xy] = beside;
    motion[id.xy] = 0.f;
    signal_0[id.xy] = 0.f;
    signal_1[id.xy] = 0.f;
    return;
  }
  const float3 position = eye.xyz + ray * depth;
  const uint random = Hash(id.x + Hash(id.y + Hash(frame)));
  const float2 white = (float2(random & 0xFFFFu, random >> 16u) + 0.5f) / 65536.f;
  const float3 tangent = normalize(cross((abs(normal.y) < 0.9f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f), normal));
  const float3 bitangent = cross(normal, tangent);
  const float turn = 6.2831853f * white.y;
  const float2 around = float2(cos(turn), sin(turn));
  const float roughness = (signal == 0u) ? 1.f : ROUGHNESS;
  float3 direction;
  if (signal == 0u) {  // the cosine's lobe
    direction = normalize((tangent * around.x + bitangent * around.y) * sqrt(white.x) + normal * sqrt(1.f - white.x));
  } else {  // GGX's half vector
    const float alpha = ROUGHNESS * ROUGHNESS;
    const float cosine = sqrt((1.f - white.x) / (1.f + (alpha * alpha - 1.f) * white.x));
    direction = reflect(look, (tangent * around.x + bitangent * around.y) * sqrt(saturate(1.f - cosine * cosine)) + normal * cosine);
  }
  float3 radiance = 0.f;
  float hit = 0.f;
  if (dot(direction, normal) > 0.f) {
    float3 hit_normal;
    uint hit_met;
    const float3 start = position + normal * 1.0e-3f;
    const float distance = Nearest(start, direction, hit_normal, hit_met);
    const bool sky = distance >= NONE;
    radiance = LightFrom(start + direction * distance, hit_met, sky);
    hit = REBLUR_FrontEnd_CompressHitDist(sky ? NRD_FP16_MAX : distance, depth, HIT_PARAMETERS, roughness);
  }
  view_z[id.xy] = depth;
  normal_roughness[id.xy] = NRD_FrontEnd_PackNormalAndRoughness(normal, roughness, 0.f);
  const float4 before = float4(position - ((met == 2u + BOXES) ? float3(walker_step, 0.f, walker_z_step) : 0.f), 1.f);
  const float3 last = float3(dot(before, last_rows[0]), dot(before, last_rows[1]), dot(before, last_rows[2]));
  // z: viewZprev - viewZ [NV: NRD README.md:442], read where Run is told of it.
  const float4 on_screen = float4((last.xy / last.z - clip) * float2(0.5f, -0.5f) * float2(rect), (last.z - depth) * depth_sign, 0.f);
  motion[id.xy] = (screen_motion == 0u) ? (float4)0.f : ((world_motion != 0.f) ? float4(before.xyz - position, 0.f) : on_screen);
  float4 second = 0.f;
  signal_0[id.xy] = (signal == 1u) ? REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(radiance, hit, true)
                                   : REBLUR_FrontEnd_PackSh(radiance, hit, direction, second, true);
  signal_1[id.xy] = second;
}

// `fill` beside the rect of the denoiser's outputs, bound as the signals.
[numthreads(8, 8, 1)]
void mark(uint3 id : SV_DispatchThreadID) {
  if (all(id.xy < rect) || any(id.xy >= textures)) return;
  signal_0[id.xy] = fill;
  signal_1[id.xy] = fill;
}

// Nrd12 wants a finishing pass (its caller's): none here.
[numthreads(8, 8, 1)]
void finish() {}
