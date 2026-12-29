/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Light Bounce's REBLUR in SH mode (REBLUR_DIFFUSE_SH, nrd_d3d12.hpp) into the shared bounce, a value each render pixel:
// NVIDIA's whole resolve at the pixel's own normal [NV: NRD README.md:659 (4.18.1): SH mode "should be treated as a must-have
// when NRD produces a lower-resolution output"; :697-699: the resolve function "to reconstruct macro details", then
// "re-jittering to reconstruct micro details"; NRD-Sample Composition.cs.hlsl:85-109, for one signal alone :135-150].
// The denoised texels under the pixel by NVIDIA's own upsampling [NV: NRD README.md:936: at quarter resolution "use
// pixelPos / 2 as texture coordinates", "Nearest Z upsampling works best for upscaling of the denoised output", its code "in
// NRD sample releases before 3.10": e63496f Composition.cs.hlsl:34-66, over the SH textures as over the others :139]: linear
// between the four, but where one of them lies 1 % or more off the pixel's depth the nearest in depth alone. Both SH textures
// are linear in the light, so their blend is the blend's SH. NVIDIA's has two render pixels a texel; Quarter's four go the
// same way here. [OURS OP-074: no light where all four are the sky: NRD writes none there (README.md:880).]
// Cloth that light goes through (the guides' GUIDE_SHEET or rt_seen_cloth.hlsl's answer, while `sheets` says that the paths let it) shows the light as it was denoised, neither
// step: NRD gets each ray's own direction, from behind too [NV: NRD-Sample a4f1be9 RaytracingShared.hlsli:1189-1195, TraceOpaque.cs.hlsl:158-170],
// and her resolve, which knows one side of a surface alone, would show .35 of what comes straight from behind (NRD.hlsli:1053-1094). Her
// unresolved colour is an official output, what the denoiser gives without SH mode [NV: NRD README.md:702, :753-756; NRD-Sample
// Composition.cs.hlsl:114-117]. [OURS OP-579: by the surface; she switches it for the whole picture. The maintainer's word, 12-29.]
// The w: minus the pixel's distance from the camera, the sky's a small one, so below 0 at every pixel: the add-on's apply
// (light_bounce_apply.hlsli) tells this form from the paths' grid by it (dlaa_bridge.h RT_SCENE_BOUNCE_SH).
// SH_OWN_WINDOW, SH_NO_REJITTER (recorder builds, RENODX_TW_TEST_NRD_SH_ARM): the test arms, the Light Bounce's own window
// (light_bounce_apply.hlsli main and BounceWindowSum: the same texels, weights and plane test) in the upsampling's place, and
// the resolve without its second step.
// Build (build.ps1, with NRD's Shaders folder): dxc -T cs_6_5 -Vn RT_NRD_FINISH_BOUNCE_SH.
#include "NRD.hlsli"
#include "../material_id.hlsli"

Texture2D<float4> sh0 : register(t0);
Texture2D<float4> positions : register(t1);  // the render pixels', w their distance from the camera (0 the sky)
Texture2D<float4> sh1 : register(t2);
Texture2D<float4> guide_normals : register(t3);  // the render pixels' the paths' light stands about (rt_reflect_normal.cs_6_5.hlsl RT_SOLID_NORMAL; 0: none)
Texture2D<float> texel_view_z : register(t4);    // the denoised texels' view depth (IN_VIEWZ)
Texture2D<unorm float> seen_cloth : register(t5);  // rt_seen_cloth.hlsli's; null: 0
RWTexture2D<float4> written : register(u0);
cbuffer Resolve : register(b0, space1) {  // NRD's root signature (NRD.hlsli NRD_CONSTANT_BUFFER_AND_SAMPLERS_SPACE_INDEX)
  float4 depth_row;  // a position's view depth: dot(float4(position, 1), depth_row)
  float3 camera;
  uint scale;    // render pixels a texel, each way
  uint2 grid;    // the denoised texels
  uint2 pixels;  // the render pixels
  uint sheets;   // the paths let light through cloth (rt_path.hlsli SeenSheetShare)
};

static const float SKY_VIEW_Z = 1.0e7f;  // rt_nrd_front.hlsl's

float ViewZ(float4 position) { return dot(float4(position.xyz, 1.f), depth_row); }

struct TexelSum {
  float4 sh0;
  float3 sh1;
  float weight;
};

#if defined(SH_OWN_WINDOW)
// A texel's own surface: its centre pixel's (rt_nrd_front.hlsl NRD_FRONT_BOUNCE).
float4 TexelPosition(int2 texel) { return positions[min(uint2(texel) * scale + scale / 2u, pixels - 1u)]; }

// Within about 20 degrees of the plane through `position` (light_bounce_apply.hlsli BounceTexelOnPlane).
bool OnPlane(float4 texel, float3 position, float3 normal) {
  const float3 to_texel = texel.xyz - position;
  return abs(dot(to_texel, normal)) <= 0.35f * length(to_texel);
}

TexelSum Window(int2 first, int2 last, float2 at, float4 position, float3 normal, bool on_plane) {
  TexelSum sum = (TexelSum)0;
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

TexelSum Upsample(uint2 pixel, float4 position, float3 normal) {
  const float2 at = (float2(pixel) - float(scale / 2u)) / float(scale);
  const int2 first = int2(ceil(at - 1.5f));
  const int2 last = int2(floor(at + 1.5f));
  const int2 near_corner = clamp(first, 0, int2(grid) - 1);
  const int2 far_corner = clamp(last, 0, int2(grid) - 1);
  const bool planar = OnPlane(TexelPosition(near_corner), position.xyz, normal) && OnPlane(TexelPosition(int2(far_corner.x, near_corner.y)), position.xyz, normal)
                      && OnPlane(TexelPosition(int2(near_corner.x, far_corner.y)), position.xyz, normal) && OnPlane(TexelPosition(far_corner), position.xyz, normal);
  TexelSum sum = (TexelSum)0;
  if (!planar) sum = Window(first, last, at, position, normal, true);
  if (sum.weight <= 0.f) sum = Window(first, last, at, position, normal, false);
  if (sum.weight > 0.f) {
    sum.sh0 /= sum.weight;
    sum.sh1 /= sum.weight;
  }
  return sum;
}
#else
TexelSum Upsample(uint2 pixel, float4 position, float3 normal) {
  const float depth = ViewZ(position);
  const float2 at = (float2(pixel) + 0.5f) / float(scale) - 0.5f;
  const float2 part = at - floor(at);
  const int2 corner = int2(floor(at));
  const float4 shares = float4((1.f - part.x) * (1.f - part.y), part.x * (1.f - part.y), (1.f - part.x) * part.y, part.x * part.y);
  TexelSum linear_sum = (TexelSum)0;
  TexelSum nearest = (TexelSum)0;
  float nearest_delta = 1.e30f;
  bool apart = false;
  [unroll]
  for (int index = 0; index < 4; ++index) {
    const int2 texel = clamp(corner + int2(index & 1, index >> 1), 0, int2(grid) - 1);
    const float texel_depth = texel_view_z[texel];
    const float delta = abs(depth - texel_depth) / depth;
    const float4 texel_sh0 = sh0[texel];
    const float3 texel_sh1 = sh1[texel].xyz;
    apart = apart || delta >= 0.01f;
    linear_sum.sh0 += texel_sh0 * shares[index];
    linear_sum.sh1 += texel_sh1 * shares[index];
    if (delta < nearest_delta) {
      nearest_delta = delta;
      nearest.sh0 = texel_sh0;
      nearest.sh1 = texel_sh1;
      nearest.weight = (texel_depth < SKY_VIEW_Z) ? 1.f : 0.f;
    }
  }
  linear_sum.weight = 1.f;
  if (apart) return nearest;
  return linear_sum;
}
#endif

// A neighbour pixel's normal and view depth for the re-jittering; 0 the sky, past the picture's edge and no normal: NVIDIA's
// step then leaves the pixel as it is.
float4 NormalAndViewZ(int2 pixel) {
  if (any(pixel < 0) || any(pixel >= int2(pixels))) return 0.f;
  const float4 position = positions[pixel];
  const float3 guide = guide_normals[pixel].xyz;
  if (position.w <= 0.f || dot(guide, guide) <= 0.5f) return 0.f;
  return float4(normalize(guide), ViewZ(position));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= pixels)) return;
  const float4 position = positions[id.xy];
  if (position.w <= 0.f) {
    written[id.xy] = float4(0.f, 0.f, 0.f, -exp2(-10.f));
    return;
  }
  const float4 here = NormalAndViewZ(int2(id.xy));
  const bool resolves = any(here.xyz != 0.f) && !(sheets != 0u && (GuideHas(guide_normals[id.xy].a, GUIDE_SHEET) || seen_cloth[id.xy] != 0.f));
  const TexelSum sum = Upsample(id.xy, position, here.xyz);
  float3 light = 0.f;
  if (sum.weight > 0.f) {
    const NRD_SG sg = REBLUR_BackEnd_UnpackSh(sum.sh0, sum.sh1);
    if (resolves) {
      const float3 view = normalize(camera - position.xyz);
      light = NRD_SG_ResolveDiffuse(sg, here.xyz, view, 1.f);
#if !defined(SH_NO_REJITTER)
      const float4 e = NormalAndViewZ(int2(id.xy) + int2(1, 0));
      const float4 w = NormalAndViewZ(int2(id.xy) + int2(-1, 0));
      const float4 n = NormalAndViewZ(int2(id.xy) + int2(0, 1));
      const float4 s = NormalAndViewZ(int2(id.xy) + int2(0, -1));
      light *= NRD_SG_ReJitter(sg, sg, view, 1.f, here.w, e.w, w.w, n.w, s.w, here.xyz, e.xyz, w.xyz, n.xyz, s.xyz).x;
#endif
    } else {
      light = NRD_SG_ExtractColor(sg);  // cloth, water, foreign draws: the light as it was denoised, its direction unread
    }
  }
  written[id.xy] = float4(light, -position.w);
}
