/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's own real light (torch_falloff.hlsli, rt_scene.hlsli, rt_light_point.hlsli, rt_di_surface.hlsli) on tests.cpp's
// cases. A fault's build takes a changed copy of one of the files (*_FILE); the include guards leave the real one out then.
#if !defined(FALLOFF_FILE)
#define FALLOFF_FILE "../../src/games/twattila/torch_falloff.hlsli"
#endif
#if !defined(SCENE_FILE)
#define SCENE_FILE "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#endif
#if !defined(SURFACE_FILE)
#define SURFACE_FILE "../../src/games/twattila/dlaa_helper/rt_di_surface.hlsli"
#endif
#if !defined(POINT_FILE)
#define POINT_FILE "../../src/games/twattila/dlaa_helper/rt_light_point.hlsli"
#endif
#if defined(LOBE_SHARES)  // a real torch's shine beside unified paths, as rt_di_shade.hlsl takes it
#define TW_POINT_LIGHT_SPLIT
#include "../../src/games/twattila/dlaa_helper/rt_lobe_shares.hlsli"
#endif
#include FALLOFF_FILE
#include SCENE_FILE
#if !defined(CAMERA_FILE)
#define CAMERA_FILE "../../src/games/twattila/dlaa_helper/rt_camera.hlsli"
#endif
#include CAMERA_FILE
#include "../../src/games/twattila/dlaa_helper/rt_light_tiles.hlsli"
#if defined(LIGHT_FILE)  // tw_point_light.hlsli as rt_di_surface.hlsli takes it, behind rt_scene.hlsli's SideCosine
#define TW_POINT_LIGHT_NVIDIA_SHINE
#define TW_POINT_LIGHT_THROUGH
#include LIGHT_FILE
#endif
#include SURFACE_FILE
#include POINT_FILE

// Two a case: the surface's place and its light; its normal and, for Wall, how far off it the rays start. A case's radius is
// light_size (a dispatch a radius).
StructuredBuffer<float4> cases : register(t0, space9);
StructuredBuffer<uint4> texels : register(t1, space9);  // a case's light surface: matte, half glossy, skin
RWStructuredBuffer<float4> results : register(u0, space9);  // three a case

static const uint SIDE = 256u;  // even points of the sphere, a side

[numthreads(1, 1, 1)]
void Light(uint3 id : SV_DispatchThreadID) {
  const float3 surface = cases[id.x * 2u].xyz;
  const uint index = (uint)cases[id.x * 2u].w;
  const float3 normal = cases[id.x * 2u + 1u].xyz;
  const DiLocalLight light = DiLightOf(index, false);
  // Of the sphere as this surface sees it: shrunk to 0.99 of the distance (squared) where the surface is in it.
  const float3 to_center = light.place.xyz - surface;
  const float falloff_radiance = (light.linear_falloff ? TORCH_FIT_LINEAR : TORCH_FIT_SMOOTH) * light.place.w * light.place.w
                                 / (3.14159265f * min(light_size * light_size, 0.99f * dot(to_center, to_center)));
  float2 mean = 0.f;     // at a hit, at the first surface
  float worst = 0.f;     // the sphere's radiance over LightPoint's chance against the falloff toward that point
  [loop]
  for (uint row = 0u; row < SIDE; ++row) {
    float2 sum = 0.f;
    [loop]
    for (uint column = 0u; column < SIDE; ++column) {
      float chance, light_distance;
      float3 direction;
      const float3 light_point = LightPoint(surface, light.place.xyz, light_size, (float2(row, column) + 0.5f) / SIDE, light.real, chance);
      sum.x += LightArriving(index, surface, normal, light_point, direction, light_distance).r;
      sum.y += DiLight(texels[id.x * 3u], surface, light, light_point).r;
      const float falloff = TorchFalloffAtPoint(light.linear_falloff, distance(light.place.xyz, surface), light.place.w, light_size);
      worst = max(worst, abs(falloff_radiance / (chance * max(falloff, 1e-30f)) - 1.f));
    }
    mean += sum / (SIDE * SIDE);
  }
  float3 direction;
  float light_distance;
  float center = LightArriving(index, surface, normal, direction, light_distance).r;
  // The whole list's torch gives what b4's of the same number does, but for the last bits (each inlined copy is ordered anew).
  float listed_distance;
  const float listed = ListedLightArriving(index, surface, normal, direction, listed_distance).r;
  if (abs(listed - center) > 1e-6f * center || abs(listed_distance - light_distance) > 1e-6f * light_distance) center = -1.f;
  results[id.x * 3u] = float4(mean, center, DiLight(texels[id.x * 3u], surface, light, light.place.xyz).r);

  // The game's light of the same lamp with its material: real / game, over the two falloffs' ratio (0: the game's is dark).
  DiLocalLight game = light;
  game.real = false;
  const float reach_left = 1.f - saturate(distance(light.place.xyz, surface) / light.place.w);
  const float share = TorchFalloff(light.linear_falloff, distance(light.place.xyz, surface), light.place.w)
                      / max(light.linear_falloff ? reach_left : (reach_left * reach_left), 1e-30f);
  float2 material = 0.f;
  for (uint model = 0u; model < 2u; ++model) {
    const float3 here = DiLight(texels[id.x * 3u + 1u + model], surface, game, light.place.xyz);
    if (all(here > 0.f)) {
      const float3 ratio = DiLight(texels[id.x * 3u + 1u + model], surface, light, light.place.xyz) / (here * share);
      material[model] = 1.f + max(abs(ratio.r - 1.f), max(abs(ratio.g - 1.f), abs(ratio.b - 1.f)));
    }
  }
  results[id.x * 3u + 1u] = float4(worst, material, light_distance);
}

// One texel's light in its two parts, of its lamp's centre; its falloff; the whole.
[numthreads(1, 1, 1)]
void Shine(uint3 id : SV_DispatchThreadID) {
  const float3 surface = cases[id.x * 2u].xyz;
  const DiLocalLight light = DiLightOf((uint)cases[id.x * 2u].w, false);
  float3 matte, shine;
  DiLight(texels[id.x], surface, light, light.place.xyz, matte, shine);
  results[id.x * 3u] = float4(matte, RealLightFalloff(light.place, light.colour * sun[uint2(SUN_LIGHT_TEXEL, 0)].w, light.linear_falloff, surface, light.place.xyz));
  results[id.x * 3u + 1u] = float4(shine, 0.f);
  results[id.x * 3u + 2u] = float4(DiLight(texels[id.x], surface, light, light.place.xyz), 0.f);
}

// A lamp's shine on a smooth thing, F0 1, two `cases` each: the way toward the lamp's middle and its distance; the camera's place and the
// gloss. As a light draw makes it, from the middle with the lamp's tangent; and the mean over the points of its sphere, as the helper's
// samples come to: even in their distance from the middle, each with its share, because a smooth thing's lobe is far smaller than the lamp.
[numthreads(1, 1, 1)]
void Lamp(uint3 id : SV_DispatchThreadID) {
  const float4 lamp = cases[id.x * 2u];
  const float4 camera = cases[id.x * 2u + 1u];
  TwPointLightSurface surface;
  surface.channel_1 = float4(0.5f, 0.5f, 1.f, camera.w);
  surface.channel_2 = float4(0.f, 0.f, 0.f, 1.f);
  surface.channel_3 = 1.f;
  surface.position = 0.f;
  surface.model = TW_POINT_LIGHT_SLM;
  float mean = 0.f;
  [loop]
  for (uint row = 0u; row < SIDE; ++row) {
    const float from_middle = (row + 0.5f) / SIDE;
    float sum = 0.f;
    [loop]
    for (uint column = 0u; column < SIDE; ++column) {
      float chance;
      const float3 light_point = LightPoint(0.f, lamp.xyz * lamp.w, light_size, float2((column + 0.5f) / SIDE, 1.f - from_middle * from_middle), true, chance);
      sum += TwPointLightNvidiaShine(surface, -normalize(light_point), camera.xyz, 0.f).r;
    }
    mean += sum * 2.f * from_middle / (SIDE * SIDE);
  }
  results[id.x] = float4(TwPointLightNvidiaShine(surface, -lamp.xyz, camera.xyz, min(light_size / lamp.w, 1.f)).r, mean, 0.f, 0.f);
}

// The kinds 0 to 15 as this trace's list and the last one's say them: linear, real, each.
[numthreads(1, 1, 1)]
void Kinds(uint3 id : SV_DispatchThreadID) {
  const DiLocalLight now = DiLightOf(id.x, false);
  const DiLocalLight last = DiLightOf(id.x, true);
  results[id.x] = float4(now.linear_falloff, now.real, last.linear_falloff, last.real);
}

// What the game's fog leaves of a real torch's light and of the game's on the way from the case's first place to its second.
[numthreads(1, 1, 1)]
void Fog(uint3 id : SV_DispatchThreadID) {
  const float3 lamp = cases[id.x * 2u].xyz;
  const float3 place = cases[id.x * 2u + 1u].xyz;
  results[id.x] = float4(TorchFogLeft(true, lamp, place), TorchFogLeft(false, lamp, place), 0.f, 0.f);
}

// The share of rays that reach the lamp from a surface behind a wall or before it, and its real light without the wall.
[numthreads(1, 1, 1)]
void Wall(uint3 id : SV_DispatchThreadID) {
  const float3 surface = cases[id.x * 2u].xyz;
  const uint index = (uint)cases[id.x * 2u].w;
  const float3 origin = surface + cases[id.x * 2u + 1u].xyz * cases[id.x * 2u + 1u].w;
  float seen = 0.f;
  float chance;
  [loop]
  for (uint ray = 0u; ray < 256u; ++ray) {
    seen += DiVisible(origin, LightPoint(surface, lights[index].xyz, light_size, (float2(ray % 16u, ray / 16u) + 0.5f) / 16.f, true, chance), NO_DRAWN_FACE) ? 1.f : 0.f;
  }
  float3 direction;
  float light_distance;
  results[id.x] = float4(seen / 256.f, LightArriving(index, surface, cases[id.x * 2u + 1u].xyz, direction, light_distance).r, light_distance, 0.f);
}
