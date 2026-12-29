/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The two walls of cells.hpp: one ray a pixel, a camera that is held, shakes by NVIDIA's tiny angle or slides to the right.
#include "../tw_rr_wall.hlsli"

// tw_rr_library.hpp Plane, behind EXTRA.
RWTexture2D<float4> reflected_albedo : register(u8);
RWTexture2D<float4> shiny_ray : register(u9);  // w: its distance
RWTexture2D<float4> matte_ray : register(u10);
RWTexture2D<float> matte_distance : register(u11);
RWTexture2D<float4> before_fog : register(u12);
RWTexture2D<float4> before_particles : register(u13);

cbuffer Frame : register(b0) {
  uint2 size;    // the inputs'
  float2 jitter;  // render pixels
  uint frame;
  uint seed;
  uint inputs_cell;    // 0: the light's steps on a wall 20 m away, 1: the inputs only Streamline's header explains
  uint step_at;        // the frame of the light's step
  uint step_frames;    // 1; planted fault: the frames over which it comes in
  float pitch;         // the camera's, radians up, and the frame before's
  float pitch_before;
  float right;         // its place to the right, metres, and the frame before's
  float right_before;
};

static const float WALL = 20.f;
static const float2 MIDDLE = float2(1920.f, 1080.f);
static const float FOCAL = 1080.f / 0.57735027f;  // output pixels, 60 degrees from the lower edge to the upper one

float3 TextureC(float2 place) { return lerp(float3(0.45f, 0.20f, 0.15f), float3(0.15f, 0.08f, 0.05f), 0.5f + 0.5f * sin((place.x + place.y) * (2.f * PI / 24.f))); }

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= size)) return;
  const float2 seen = WallPlace(id.xy, size.x, jitter);
  const float3 view_ray = float3((seen - MIDDLE) * float2(1.f, -1.f) / FOCAL, 1.f);
  const float3 ray = float3(view_ray.x, view_ray.y * cos(pitch) + sin(pitch), cos(pitch) - view_ray.y * sin(pitch));
  const float metres = WALL / ray.z;  // the depth: view_ray.z is 1
  const float3 hit = float3(right, 0.f, 0.f) + ray * metres;
  const float2 place = MIDDLE + hit.xy * float2(1.f, -1.f) * (FOCAL / WALL);
  depth[id.xy] = HardwareDepth(metres);
  motion[id.xy] = 0.f;  // of a held camera every bit of it
  if (pitch != pitch_before || right != right_before) {
    const float3 from = hit - float3(right_before, 0.f, 0.f);
    const float3 before = float3(from.x, from.y * cos(pitch_before) - from.z * sin(pitch_before), from.y * sin(pitch_before) + from.z * cos(pitch_before));
    motion[id.xy] = (MIDDLE + before.xy * float2(1.f, -1.f) * (FOCAL / before.z) - seen) * (size.x / OUTPUT_WIDTH);
  }
  normals[id.xy] = float4(0.f, 0.f, -1.f, 0.f);
  const float3 random = Random(id.xy, frame, seed, 0u);

  if (inputs_cell == 0u) {
    // The squares 1 and 3 get twice the light at the step, 2 and 4 half of it, 5 none; 3 and 4 have no noise.
    float2 inside;
    const uint square = SquareAt(place, inside);
    const float3 texture_here = TextureA(place);
    const float stepped = saturate((float(frame) - float(step_at) + 1.f) / step_frames);
    const float light = (square == 1u || square == 3u) ? lerp(1.f, 2.f, stepped) : (square == 2u || square == 4u) ? lerp(1.f, 0.5f, stepped) : 1.f;
    color[id.xy] = float4(texture_here * light * ((square == 3u || square == 4u) ? 1.f : OneRay(random.x)), 1.f);
    diffuse_albedo[id.xy] = texture_here;
    specular_albedo[id.xy] = 0.04f;
    roughness[id.xy] = 0.9f;
    extra[id.xy] = 0.f;
    return;
  }

  // Fields of 480 pixels on the wall, a noisy mirror and a noisy matte one by turns; in the mirrors a wall 10 m behind the camera's side of it.
  const int2 field = int2(floor(place / 480.f));
  const bool mirror = ((field.x + field.y) & 1) != 0;
  const float3 shiny = reflect(normalize(ray), float3(0.f, 0.f, -1.f));
  const float3 reflected = TextureC((hit.xy + ray.xy * (10.f / ray.z)) * (FOCAL / 30.f));
  const float shiny_metres = 10.f / -shiny.z;
  const float height = sqrt(1.f - random.y);
  const float side = sqrt(random.y);
  const float3 matte = float3(side * cos(2.f * PI * random.z), side * sin(2.f * PI * random.z), -height);
  const float matte_metres = 1.f + 8.f * random.z;
  const float3 lit = OneRay(random.x) * (mirror ? 0.9f * reflected : TextureA(place));
  const float3 fogged = (seen.y > 1080.f) ? lerp(lit, 0.5f, 0.4f) : lit;
  const float2 flake = frac((seen + float2(5.f, 9.f) * frame) / 64.f) - 0.5f;  // particles of 16 pixels in the picture's right third, falling
  color[id.xy] = float4((seen.x > 2560.f && dot(flake, flake) < 0.0156f) ? 2.f : fogged, 1.f);
  diffuse_albedo[id.xy] = mirror ? 0.f : TextureA(place);
  specular_albedo[id.xy] = mirror ? 0.9f : 0.04f;
  roughness[id.xy] = mirror ? 0.05f : 0.9f;
  extra[id.xy] = shiny_metres;
  reflected_albedo[id.xy] = float4(reflected, 1.f);
  shiny_ray[id.xy] = float4(shiny, shiny_metres);
  matte_ray[id.xy] = float4(matte, matte_metres);
  matte_distance[id.xy] = matte_metres;
  before_fog[id.xy] = float4(lit, 1.f);
  before_particles[id.xy] = float4(fogged, 1.f);
}
