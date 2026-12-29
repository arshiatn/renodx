/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's scene: thin and wide things before a sky by formula, seen by a camera that is held or turns to the right.
#include "../../src/games/twattila/rr_specular.hlsli"
#include "../tw_rr_wall.hlsli"

cbuffer Frame : register(b0) {
  uint2 size;    // the inputs'
  float2 jitter;  // render pixels
  uint frame;
  uint seed;
  uint truth;  // 1: the picture without noise, 256 samples a pixel; its fourth number: the things' share, 2 more on thin things' ground, 4 more in the strip of stars
  uint day;
  uint sky_guide;  // GUIDE_*
  uint fogged_guides;
  float fog;  // its share of the light, on the things and in the sky
  float yaw;  // the camera's, radians to the right, and the frame before's
  float yaw_before;
};

#define GUIDE_GRAY    0u  // [NV: DLSS-RR Integration Guide 310.9.16 3.4.1]
#define GUIDE_RTXPT   1u  // [NV: RTXPT DenoisingGuidesBaker.hlsl:350-357, :475-480]
#define GUIDE_DENOISE 2u  // [NV: vk_denoise_dlssrr primary_rgen.slang:359-362, ray_common.slang:62-67]
#define GUIDE_ONE     3u  // [NV: dx12_forest_ray_tracing raytrace_beauty_gi.rgen.hlsl:910], the fog laid over it behind
#define GUIDE_RANDOM  4u  // the control
#define GUIDE_BESIDE  5u  // planted fault: RTXPT's of the picture 8 output pixels to the right
#define GUIDE_SMOKE   6u  // planted fault: RTXPT's with a card of smoke in it, 4 pixels a frame

static const float2 MIDDLE = float2(1920.f, 1080.f);
static const float FOCAL = 1080.f / 0.57735027f;
static const float2 LOW = float2(1152.f, 568.f);  // the judged piece, 1536 x 1024
static const float3 FOG_REFLECTANCE = float3(0.80f, 0.85f, 0.90f);

float Hash2(int2 cell) {
  uint2 v = uint2(cell) * 1664525u + 1013904223u;
  v.x += v.y * 1664525u;
  v.y += v.x * 1664525u;
  v ^= v >> 16;
  v.x += v.y * 1664525u;
  v.y += v.x * 1664525u;
  return ((v.x ^ (v.x >> 16)) >> 8) / 16777216.f;
}
float SmoothNoise(float2 at) {
  const int2 cell = int2(floor(at));
  const float2 inside = at - floor(at);
  const float2 share = inside * inside * (3.f - 2.f * inside);
  return lerp(lerp(Hash2(cell), Hash2(cell + int2(1, 0)), share.x), lerp(Hash2(cell + int2(0, 1)), Hash2(cell + int2(1, 1)), share.x), share.y);
}

struct Scene {
  float3 light;   // without noise and fog
  float3 albedo;  // of a thing
  bool thing;
  bool thin;   // the ground of the poles under a pixel and of the crowns
  bool stars;  // the made-up strip
};

// The scene repeats every 1536 pixels to the right.
Scene SceneAt(float2 place) {
  Scene scene;
  scene.albedo = 0.f;
  scene.thing = false;
  const float3 tint = day != 0u ? float3(0.85f, 1.f, 1.18f) : float3(0.75f, 0.95f, 1.35f);
  float clouds = 0.f;
  float height = 0.5f;
  [loop] for (float width = 256.f; width >= 2.f; width *= 0.5f) {  // clouds down to 2 pixels
    clouds += height * SmoothNoise(place / width);
    height *= 0.6f;
  }
  clouds = saturate((clouds / 1.24f - 0.25f) * 2.f);
  const float2 at = float2(frac((place.x - LOW.x) / 1536.f) * 1536.f, place.y - LOW.y);
  scene.light = (day != 0u ? lerp(6.8f, 11.5f, clouds) : lerp(0.065f, 0.175f, clouds)) * tint;
  if (day == 0u && length(at - float2(1050.f, 330.f)) < 24.f) scene.light = 1.7f * float3(1.f, 0.97f, 0.9f);
  scene.stars = day == 0u && at.y >= 900.f && at.x > 760.f;
  if (scene.stars) {
    const int2 cell = int2(floor(place / 24.f));
    const float2 star = 24.f * (float2(cell) + 0.1f + 0.8f * float2(Hash2(cell), Hash2(cell + int2(911, 357))));
    if (all(abs(place - star) < 0.5f)) scene.light *= 8.f;
  }

  static const float WIDTHS[4] = {0.3f, 0.7f, 1.5f, 4.f};
  static const float ALBEDOS[3] = {0.06f, 0.16f, 0.35f};
  uint shade = 0u;  // which of the three albedos
  scene.thin = false;
  if (at.x < 768.f) {  // twelve slanted poles
    const float along = clamp(at.x - 0.03f * at.y, 0.f, 767.f);
    const uint pole = uint(along / 64.f);
    shade = pole / 4u;
    scene.thin = (pole % 4u) < 2u;
    scene.thing = abs(along - 64.f * pole - 32.f) * 0.99955f < 0.5f * WIDTHS[pole % 4u];
  } else if (length(at - float2(960.f, 620.f)) < 170.f) {  // a crown: half of its leaves of half a pixel are there
    shade = uint(clamp((at.x - 790.f) / 113.4f, 0.f, 2.f));
    scene.thin = true;
    scene.thing = Hash2(int2(floor(place * 2.f))) < 0.5f;
  } else if (at.x > 1170.f && at.x < 1506.f) {  // a block of towers with battlements
    shade = uint((at.x - 1170.f) / 112.f);
    scene.thing = at.y > (frac(at.x / 28.f) < 0.5f ? 420.f : 440.f);
  }
  if (scene.thing) {
    const float below = shade == 0u ? (day != 0u ? 1.7f : 0.9f) : shade == 1u ? 0.5f : 0.1f;  // stops under the sky's middle light
    scene.albedo = ALBEDOS[shade] * float3(1.05f, 1.f, 0.9f);
    scene.light = (day != 0u ? 9.f : 0.12f) * exp2(-below) * float3(1.05f, 1.f, 0.9f);
  }
  return scene;
}

float3 Fogged(float3 light) { return lerp(light, (day != 0u ? 9.f : 0.12f) * FOG_REFLECTANCE, fog); }

// Where the place that is seen at `seen` lies in the picture of a camera turned by `angle` more to the right.
float2 Turned(float2 seen, float angle) {
  const float3 ray = float3((seen - MIDDLE) / FOCAL, 1.f);
  const float2 turned = float2(ray.x * cos(angle) - sin(angle), ray.x * sin(angle) + cos(angle));
  return MIDDLE + float2(turned.x, ray.y) * (FOCAL / turned.y);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= size)) return;
  if (truth != 0u) {
    const float2 corner = float2(id.xy) - LOW;
    if (any(corner < 0.f) || corner.x >= 1536.f || corner.y >= 1024.f) return;
    float3 sum = 0.f;
    float things = 0.f;
    bool thin = false;
    bool stars = false;
    [loop] for (uint index = 0u; index < 256u; ++index) {
      const Scene scene = SceneAt(Turned(float2(id.xy) + (float2(index % 16u, index / 16u) + 0.5f) / 16.f, -yaw));
      sum += Fogged(scene.light);
      things += scene.thing ? 1.f : 0.f;
      thin = thin || scene.thin;
      stars = stars || scene.stars;
    }
    color[id.xy] = float4(sum / 256.f, things / 256.f + (thin ? 2.f : 0.f) + (stars ? 4.f : 0.f));
    return;
  }

  const float2 seen = WallPlace(id.xy, size.x, jitter);
  const Scene scene = SceneAt(Turned(seen, -yaw));
  const float3 random = Random(id.xy, frame, seed, 0u);
  const float3 light = Fogged(scene.thing ? scene.light * OneRay(random.x) : scene.light);
  color[id.xy] = float4(light, 1.f);
  depth[id.xy] = scene.thing ? HardwareDepth(60.f) : 1.f;
  motion[id.xy] = yaw != yaw_before ? (Turned(seen, yaw_before - yaw) - seen) * (size.x / OUTPUT_WIDTH) : 0.f;
  float3 albedo = scene.albedo;
  if (!scene.thing) {
    albedo = 0.5f;
    if (sky_guide == GUIDE_RTXPT) albedo = RrGlowAlbedo(0.f, light);
    if (sky_guide == GUIDE_DENOISE) albedo = light / (1.f + max(light.r, max(light.g, light.b)));
    if (sky_guide == GUIDE_ONE) albedo = 1.f;
    if (sky_guide == GUIDE_RANDOM) albedo = Random(id.xy, frame, seed, 1u);
    if (sky_guide == GUIDE_BESIDE) albedo = RrGlowAlbedo(0.f, Fogged(SceneAt(Turned(seen + float2(8.f, 0.f), -yaw)).light));
    if (sky_guide == GUIDE_SMOKE) {
      const float2 card = abs(float2(seen.x - LOW.x - frac(4.f * frame / 1536.f) * 1536.f, seen.y - 1080.f));
      albedo = RrGlowAlbedo(0.f, light * ((card.x < 200.f && card.y < 300.f) ? 0.3f : 1.f));
    }
  }
  if (fogged_guides != 0u) albedo = lerp(FOG_REFLECTANCE, albedo, 1.f - fog);  // [NV: dx12_forest_ray_tracing fog_apply.comp.hlsl:245]
  const float3 specular = scene.thing ? 0.04f * (fogged_guides != 0u ? 1.f - fog : 1.f) : 0.f;
  diffuse_albedo[id.xy] = RrDiffuseAlbedo(albedo, specular);
  specular_albedo[id.xy] = specular;
  normals[id.xy] = scene.thing ? float4(0.f, 0.f, -1.f, 0.f) : 0.f;
  roughness[id.xy] = scene.thing ? 0.9f : 0.f;
  extra[id.xy] = 0.f;
}
