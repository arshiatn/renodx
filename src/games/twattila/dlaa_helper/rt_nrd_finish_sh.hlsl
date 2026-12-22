/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Light Bounce's REBLUR in SH mode (REBLUR_DIFFUSE_SH, nrd_d3d12.hpp) into the shared bounce, a value each render pixel:
// NVIDIA's SG resolve at the pixel's own normal [NV: NRD README.md:657 (4.18.1): SH mode "should be treated as a must-have
// when NRD produces a lower-resolution output"; :675: the resolve reads the full-resolution guides, and spatial upscaling
// "remains the application's responsibility"; NRD.hlsli REBLUR_BackEnd_UnpackSh, NRD_SG_ResolveDiffuse]. That upscaling is
// the Light Bounce's own window (light_bounce_apply.hlsli main and BounceWindowSum: the same texels, weights and plane
// test), over the two SH textures: each of their channels is linear in the light, so a blend of them is the blend's SH. The
// w: the pixel's distance from the camera (0 the sky), as the paths write it.
// Build (build.ps1, with NRD's Shaders folder): dxc -T cs_6_5 -Vn RT_NRD_FINISH_BOUNCE_SH.
#include "NRD.hlsli"

Texture2D<float4> sh0 : register(t0);
Texture2D<float4> positions : register(t1);  // the render pixels', w their distance from the camera (0 the sky)
Texture2D<float4> sh1 : register(t2);
Texture2D<float4> guide_normals : register(t3);  // the render pixels' (x 0: none)
RWTexture2D<float4> written : register(u0);
cbuffer Resolve : register(b0, space1) {  // NRD's root signature (NRD.hlsli NRD_CONSTANT_BUFFER_AND_SAMPLERS_SPACE_INDEX)
  uint2 grid;    // the denoised texels
  uint2 pixels;  // the render pixels
  uint scale;    // render pixels a texel, each way
};

// A texel's own surface: its centre pixel's (rt_nrd_front.hlsl NRD_FRONT_BOUNCE).
float4 TexelPosition(int2 texel) { return positions[min(uint2(texel) * scale + scale / 2u, pixels - 1u)]; }

// Within about 20 degrees of the plane through `position` (light_bounce_apply.hlsli BounceTexelOnPlane).
bool OnPlane(float4 texel, float3 position, float3 normal) {
  const float3 to_texel = texel.xyz - position;
  return abs(dot(to_texel, normal)) <= 0.35f * length(to_texel);
}

struct WindowSum {
  float4 sh0;
  float3 sh1;
  float weight;
};

WindowSum Window(int2 first, int2 last, float2 at, float4 position, float3 normal, bool on_plane) {
  WindowSum sum = (WindowSum)0;
  [loop]
  for (int y = first.y; y <= last.y; ++y) {
    [loop]
    for (int x = first.x; x <= last.x; ++x) {
      const int2 texel = int2(x, y);
      if (any(texel < 0) || any(texel >= int2(grid))) continue;
      const float4 surface = TexelPosition(texel);
      if (surface.w <= 0.f || (on_plane && !OnPlane(surface, position.xyz, normal))) continue;
      const float2 offset = float2(texel) - at;
      const float weight = exp2(-0.25f * dot(offset, offset)) * saturate(1.f - abs(surface.w - position.w) / (0.030001808f * position.w));
      if (weight <= 0.f) continue;
      sum.sh0 += sh0[texel] * weight;
      sum.sh1 += sh1[texel].xyz * weight;
      sum.weight += weight;
    }
  }
  return sum;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= pixels)) return;
  const float4 position = positions[id.xy];
  if (position.w <= 0.f) {
    written[id.xy] = 0.f;
    return;
  }
  const float3 guide = guide_normals[id.xy].xyz;
  const bool held = dot(guide, guide) > 0.5f;
  const float3 normal = held ? normalize(guide) : 0.f;
  WindowSum sum;
  if (scale <= 1u) {
    sum.sh0 = sh0[id.xy];
    sum.sh1 = sh1[id.xy].xyz;
    sum.weight = 1.f;
  } else {
    const float2 at = (float2(id.xy) - float(scale / 2u)) / float(scale);
    const int2 first = int2(ceil(at - 1.5f));
    const int2 last = int2(floor(at + 1.5f));
    const int2 near_corner = clamp(first, 0, int2(grid) - 1);
    const int2 far_corner = clamp(last, 0, int2(grid) - 1);
    const bool planar = OnPlane(TexelPosition(near_corner), position.xyz, normal) && OnPlane(TexelPosition(int2(far_corner.x, near_corner.y)), position.xyz, normal)
                        && OnPlane(TexelPosition(int2(near_corner.x, far_corner.y)), position.xyz, normal) && OnPlane(TexelPosition(far_corner), position.xyz, normal);
    sum = (WindowSum)0;
    if (!planar) sum = Window(first, last, at, position, normal, true);
    if (sum.weight <= 0.f) sum = Window(first, last, at, position, normal, false);
  }
  float3 light = 0.f;
  if (sum.weight > 0.f) {
    const NRD_SG sg = REBLUR_BackEnd_UnpackSh(sum.sh0 / sum.weight, sum.sh1 / sum.weight);
    // The view vector and roughness are read by neither path NRD ships (NRD.hlsli, the "fancier" form is off). No normal
    // (water, foreign draws): the light as it was denoised, its direction unread.
    light = held ? NRD_SG_ResolveDiffuse(sg, normal, normal, 1.f) : NRD_SG_ExtractColor(sg);
  }
  written[id.xy] = float4(light, position.w);
}
