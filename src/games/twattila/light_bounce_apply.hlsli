/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental), pass 3 of 3 (light_bounce.hpp): the bounce (light_bounce_trace) brought up to this pixel
// from its nearest texels, by distance, by how close their depth is to the pixel's and by whether their surface lies on
// the pixel's plane (smoothing the trace's per-texel noise without crossing edges or creases), x the pixel's diffuse
// albedo and the Light Bounce strength, added to the light buffer. Drawn with each sun light draw (its pixels; with the
// game's MSAA each sample, as its own MSAA sun light does, or with LIGHT_BOUNCE_PIXEL once per pixel at sample 0, written
// to each of its samples the draw covers; shades them: their G-buffer there, light_bounce_gbuffer.hlsli). Game-neutral:
// the includer defines first (its light_bounce.hlsli):
//   float3 BounceViewPosition(int2 texel)   the view-space position at that pixel
//   float3 BounceViewNormal(int2 texel)     the view-space normal there
//   float3 BounceDiffuseAlbedo(int2 texel)  its diffuse colour, as the game's ambient light takes it (0: none)
// Directional Light Bounce (LB.directional, bitmask_sh.hlsli): the light at the pixel's own normal from the texels'
// (g, w) and zonal amplitude (t56-t57) as a gain on the bounce (its colour kept): 0 to 4 x, against at least 1% of the
// brightest texel's light (rvs_ S6; shg_ S0 11.5). From the window's texels of the pixel's surface: the same weights x
// the denoiser's facing^8 between their trace normal (t47) and the pixel's (across a crease the other plane's form,
// taken 90 degrees off, went to 0; none: the bounce as without it). The window blends texels of different trace normals
// as the denoiser's taps do, so the same half transport (LB.transport): between each texel's own value at the pixel's
// normal (1: sharp, darker over bumps) and their blend pinned at their mean trace normal, then taken to the pixel's (0:
// unbiased, softer); exact on a plane (shg_ design 4.1 step 5's contingency, test/tw_bounce_sh item 4).
#include "./bitmask_sh.hlsli"
#include "./light_bounce.h"
#include "./light_bounce_geometry.hlsli"
#if defined(BOUNCE_OVERLAY)
#include "./light_bounce_overlay.hlsli"
#endif

// What the game's sun draw does to all of its light at its end, done to the light added after it (none: a game whose includer
// says nothing).
#if !defined(BOUNCE_LAST_STEPS)
#define BOUNCE_LAST_STEPS(texel, added) (added)
#endif

Texture2D<float4> t_bounce : register(t41);
// LIGHT_BOUNCE_OPEN (light_bounce_open, before the sun draws): the trace's open share brought up to the pixel by this very window, so
// open + covered stays 1 there; what the sun draws multiply their ambient light by.
#if defined(LIGHT_BOUNCE_OPEN)
Texture2D<float> t_open : register(t66);
#endif
// Bound by the includer's game for some draws: texel (5, 0)'s w their share of the bounce (Attila's Path-Traced Ambient on
// its foliage: their ambient's scale, rt_sun.cs_5_0.hlsl); unbound reads 0: all of it.
Texture2D<float4> t_bounce_share : register(t52);
Texture2D<float4> t_bounce_sh : register(t56);
Texture2D<float> t_bounce_zonal : register(t57);

// LIGHT_BOUNCE_RESOLVED (Attila 64's builds, whose ray tracing may resolve the bounce at every pixel: NRD's SH mode, rt_core.hpp
// ResolvedBounce): LB.texel_centre is below 0 while it was asked for, w below 0 where it came. The others never ask.
#if defined(LIGHT_BOUNCE_RESOLVED)
#define BOUNCE_TEXEL_CENTRE abs(LB.texel_centre)
#else
#define BOUNCE_TEXEL_CENTRE LB.texel_centre
#endif

// Directional: the window's sums of the pixel's surface (x their weight): the light's luminance, (g, w), the zonal
// amplitude, each texel's own zonal term at the pixel's normal, the trace normals; the weight; the brightest luminance.
struct BounceShSum {
  float y0;
  float4 sh;
  float zonal;
  float zonal_at_pixel;
  float3 trace_normal;
  float weight;
  float brightest;
};

// Whether bounce texel `neighbour`'s surface (at its sample pixel, LB.texel_centre into its block of `scale` pixels) lies
// on the plane through pixel `texel`'s `position` facing `normal`: within about 20 degrees of it. The pixel's own sample lies
// on it by identity: rebuilt from depth again its place need not be `position` bit for bit, and 0 <= 0.35 x 0 then fails.
bool BounceTexelOnPlane(int2 neighbour, int scale, int2 texel, float3 position, float3 normal) {
  const int2 sample_pixel = neighbour * scale + (int)BOUNCE_TEXEL_CENTRE;
  const float3 to_texel = BounceViewPosition(sample_pixel) - position;
  return all(sample_pixel == texel) || abs(dot(to_texel, normal)) <= 0.35f * length(to_texel);
}

// The bounce texels first..last weighed by their distance from `at` and by how close their depth is to `distance` (rgb x
// weight, weight); with `on_plane` only those on the pixel's plane (BounceTexelOnPlane). Directional: `sh`.
float4 BounceWindowSum(int2 first, int2 last, float2 at, float distance, bool on_plane, int scale, int2 texel, float3 position, float3 normal,
                       out BounceShSum sh) {
  float4 sum = 0.f;
  sh = (BounceShSum)0;
  [loop]
  for (int y = first.y; y <= last.y; ++y) {
    [loop]
    for (int x = first.x; x <= last.x; ++x) {
      const int2 neighbour = int2(x, y);
      const float2 offset = float2(neighbour) - at;
#if defined(LIGHT_BOUNCE_OPEN)
      const float4 bounce = float4(t_open.Load(int3(neighbour, 0)).xxx, t_bounce.Load(int3(neighbour, 0)).a);
#else
      const float4 bounce = t_bounce.Load(int3(neighbour, 0));
#endif
      const float near = exp2(-0.25f * dot(offset, offset));
#if defined(LIGHT_BOUNCE_RESOLVED)
      const float surface = (scale == 1) ? abs(bounce.a) : bounce.a;  // below 0: a value resolved at the pixel (main)
#else
      const float surface = bounce.a;
#endif
      const float similar = saturate(1.f - abs(surface - distance) / (0.030001808f * distance));
      const float weight = (surface > 0.f) ? (near * similar) : 0.f;
      if (!on_plane || BounceTexelOnPlane(neighbour, scale, texel, position, normal)) {
        sum += float4(bounce.rgb, 1.f) * weight;
        [branch]
        if (BOUNCE_DIRECTIONAL && weight > 0.f) {
          const float3 trace_normal = LoadGeometry(neighbour, 0u, 0u).normal;
          const float sh_weight = weight * pow(saturate(dot(trace_normal, normal)), 8.f);
          [branch]
          if (sh_weight > 0.f) {
            const float4 g_w = t_bounce_sh.Load(int3(neighbour, 0));
            const float zonal = t_bounce_zonal.Load(int3(neighbour, 0));
            const float g_squared = dot(g_w.xyz, g_w.xyz);
            const float axis_cosine = (g_squared > 0.f) ? dot(normal, g_w.xyz) * rsqrt(g_squared) : 0.f;
            const float y0 = dot(bounce.rgb, BITMASK_SH_LUMINANCE);
            sh.y0 += y0 * sh_weight;
            sh.sh += g_w * sh_weight;
            sh.zonal += zonal * sh_weight;
            sh.zonal_at_pixel += zonal * (3.f * axis_cosine * axis_cosine - 1.f) * sh_weight;
            sh.trace_normal += trace_normal * sh_weight;
            sh.weight += sh_weight;
            sh.brightest = max(sh.brightest, y0);
          }
        }
      }
    }
  }
  return sum;
}

// Bounce texel `texel`'s sums alone, by weight 1 (a weight divided out again took some of them one 16-bit step down,
// BitmaskShPinned), where its trace faced the pixel's side.
BounceShSum BounceTexelSh(int2 texel, float3 bounce, float3 normal) {
  BounceShSum sh = (BounceShSum)0;
  const float3 trace_normal = LoadGeometry(texel, 0u, 0u).normal;
  [branch]
  if (dot(trace_normal, normal) > 0.f) {
    sh.sh = t_bounce_sh.Load(int3(texel, 0));
    sh.zonal = t_bounce_zonal.Load(int3(texel, 0));
    const float g_squared = dot(sh.sh.xyz, sh.sh.xyz);
    const float axis_cosine = (g_squared > 0.f) ? dot(normal, sh.sh.xyz) * rsqrt(g_squared) : 0.f;
    sh.zonal_at_pixel = sh.zonal * (3.f * axis_cosine * axis_cosine - 1.f);
    sh.y0 = dot(bounce, BITMASK_SH_LUMINANCE);
    sh.brightest = sh.y0;
    sh.trace_normal = trace_normal;
    sh.weight = 1.f;
  }
  return sh;
}

void main(float4 v0 : SV_Position0,
#if defined(LIGHT_BOUNCE_MSAA) && !defined(LIGHT_BOUNCE_PIXEL)
          uint sample_index : SV_SampleIndex,
#endif
          out float4 o0 : SV_Target0) {
#if defined(LIGHT_BOUNCE_MSAA) && !defined(LIGHT_BOUNCE_PIXEL)
  bounce_sample = sample_index;
#endif
  const int2 texel = int2(v0.xy);
  const float3 position = BounceViewPosition(texel);
  const float distance = length(position);
  const float3 normal = BounceViewNormal(texel);
#if defined(LIGHT_BOUNCE_DIRECT)
  // The bounce texel is this pixel (scale 1) and a denoiser works on it (light_bounce.hpp): its light alone, as RTXPT's
  // combine takes its denoised or DLSS-RR's irradiance [NV: RTXPT DeferredLightingCombine.hlsl:50, no filter]. Directional
  // Light Bounce's sums: this texel's alone (its depth and plane are the pixel's own).
#if defined(LIGHT_BOUNCE_OPEN)
  o0 = pow(clamp(t_open.Load(int3(texel, 0)), 1e-4f, 1.f), LB.open_strength);  // as the bounce there: this texel's alone
  return;
#endif
  float3 bounce = t_bounce.Load(int3(texel, 0)).rgb;
  BounceShSum sh = (BounceShSum)0;
  [branch]
  if (BOUNCE_DIRECTIONAL) {
    sh = BounceTexelSh(texel, bounce, normal);
  }
#else
  const int scale = (int)LB.scale;
#if defined(LIGHT_BOUNCE_RESOLVED)
  // Resolved at every pixel's own normal by the ray tracing (NRD's SH mode, rt_nrd_finish_sh.hlsl: w minus the distance, at
  // every pixel): the pixel's own value, not smoothed again. An MSAA sample of another surface: its neighbours of that depth.
  // Where the ray tracing was asked so and could not, its bounce lies at its texels here, w from 0 on: the window below.
  [branch]
  if (LB.texel_centre < 0.f && t_bounce.Load(int3(0, 0, 0)).w < 0.f) {
    BounceShSum unused;
    float4 resolved = BounceWindowSum(texel, texel, float2(texel), distance, false, 1, texel, position, normal, unused);
    [branch]
    if (!(resolved.a > 0.f)) resolved = BounceWindowSum(texel - 1, texel + 1, float2(texel), distance, false, 1, texel, position, normal, unused);
    const float share = t_bounce_share.Load(int3(5, 0, 0)).w;
    const float3 added = (resolved.a > 0.f) ? BounceDiffuseAlbedo(texel) * (resolved.rgb / resolved.a) * LB.strength * ((share > 0.f) ? share : 1.f) : 0.f;
    o0 = float4(BOUNCE_LAST_STEPS(texel, added), 0.f);
    return;
  }
#endif
  // The texels whose pixel (where the trace took it: the block's top-left, the rays' its centre) lies within 1.5 texels
  // each way of this one: 3 a side, 4 where it falls halfway. The 3 x 3 around this pixel's texel, each at its top-left,
  // moved the rays' bounce 0.6 px toward the top-left at Half (0.8 at Quarter), the screen-space trace's 0.4 (1.2) the
  // other way (reference_suite_review I3, tools\tw\reference\census\i3_shift.py).
  const float2 at = (float2(texel) - BOUNCE_TEXEL_CENTRE) / scale;
  const int2 first = int2(ceil(at - 1.5f));
  const int2 last = int2(floor(at + 1.5f));
  // Only the texels whose surface (at their sample pixel) lies on this pixel's plane, as rt_lights takes its ratio texels:
  // across a crease the other face's, lit by a light this one's isn't or facing it more, made bright and dark lines along
  // corners and edges (the bug2_ harness's truth mode, Torch and Fire Light from Path Tracing at Half: at concave corners
  // 21.5% of the lit pixel-frames a quarter over the exact light and 6.4% under, with the test 17.0% and 2.2%; at edges
  // 9.8% / 6.4%, with it 7.4% / 2.8%; elsewhere the same). Within about 20 degrees of the plane: a normal map's tilt of 15
  // degrees changed nothing; at rt_lights' 0.2 (11 degrees) it doubled the noise elsewhere. The window's four corner
  // texels first: all on the plane, no crease crosses it and every texel counts (each texel's own test on every pixel cost
  // the apply 0.14 -> 0.33 ms at 4K, the corners 0.19). None on the plane: all of them, as before.
  const bool window_planar = BounceTexelOnPlane(first, scale, texel, position, normal) && BounceTexelOnPlane(int2(last.x, first.y), scale, texel, position, normal)
                             && BounceTexelOnPlane(int2(first.x, last.y), scale, texel, position, normal) && BounceTexelOnPlane(last, scale, texel, position, normal);
  float4 kept = 0.f;
  BounceShSum sh = (BounceShSum)0;
  [branch]
  if (!window_planar) kept = BounceWindowSum(first, last, at, distance, true, scale, texel, position, normal, sh);
  [branch]
  if (!(kept.a > 0.f)) kept = BounceWindowSum(first, last, at, distance, false, scale, texel, position, normal, sh);
  // No texel within the window's 3 % of the pixel's distance (level ground from about 139 m on at 4K and Half: the next
  // texel's row lies farther off than that): the nearest in depth alone, never nothing [NV: NRD README.md:936 (4.18.1),
  // "Nearest Z" upsampling; NRD-Sample c51b24dc3ab0 Composition.cs.hlsl:34-66]. Not the sky's texels (a 0) nor those past
  // the view's part (older frames'). A pixel of the sky (light_bounce_trace.hlsli's bound) has none [NV: the same file:98-107].
  [branch]
  if (!(kept.a > 0.f) && distance < 1e5f) {
    uint2 size;
    t_bounce.GetDimensions(size.x, size.y);
    const int2 view_last = min(last, int2(BounceRegionLast(0u, size)));
    int2 nearest = 0;
    float nearest_difference = 1.e30f;
    [loop]
    for (int y = max(first.y, 0); y <= view_last.y; ++y) {
      [loop]
      for (int x = max(first.x, 0); x <= view_last.x; ++x) {
        const float surface = t_bounce.Load(int3(x, y, 0)).a;
        const float difference = abs(surface - distance);
        if (surface > 0.f && difference < nearest_difference) {
          nearest = int2(x, y);
          nearest_difference = difference;
        }
      }
    }
    [branch]
    if (nearest_difference < 1.e30f) {
#if defined(LIGHT_BOUNCE_OPEN)
      kept = float4(t_open.Load(int3(nearest, 0)).xxx, 1.f);
#else
      kept = float4(t_bounce.Load(int3(nearest, 0)).rgb, 1.f);
#endif
      [branch]
      if (BOUNCE_DIRECTIONAL) {
        sh = BounceTexelSh(nearest, kept.rgb, normal);
      }
    }
  }
#if defined(LIGHT_BOUNCE_OPEN)
  // The very texels the bounce takes, the nearest in depth too: open + covered stays 1. None: the sky, open.
  o0 = pow(clamp((kept.a > 0.f) ? (kept.r / kept.a) : 1.f, 1e-4f, 1.f), LB.open_strength);  // 1e-4: as bitmask_ssao.hlsli, 0 to the power 0
  return;
#endif
  float3 bounce = (kept.a > 0.f) ? (kept.rgb / kept.a) : 0.f;
#endif
  // Directional: at the pixel's normal. With taps almost 90 degrees off it the sums are tiny: each divided by
  // the weight first (the square of the trace normals' own sum underflowed, its normalize made a black pixel:
  // test/tw_bounce_sh item 7). [OURS: below 1e-30 the sums themselves leave the float's range; the bounce as without it.]
  [branch]
  if (BOUNCE_DIRECTIONAL && sh.weight > 1e-30f) {
    const float y0 = sh.y0 / sh.weight;
    const float4 g_w = sh.sh / sh.weight;
    // Each texel's own value at the pixel's normal; their blend pinned at their mean trace normal (each within 90 degrees
    // of the pixel's: never 0), then taken to it.
    const float sharp = y0 - g_w.w + dot(g_w.xyz, normal) + sh.zonal_at_pixel / sh.weight;
    const BitmaskShLight pinned = BitmaskShPinned(g_w.xyz, sh.zonal / sh.weight, normalize(sh.trace_normal / sh.weight));
    const float smooth = BitmaskShEvaluate(y0, float4(pinned.g, pinned.w), pinned.zonal, normal);
    // Against their own Y0 (the same weights: Y(n) / Y0, the design's gain), on the window's light.
    bounce *= clamp(lerp(smooth, sharp, LB.transport) / max(y0, 0.01f * sh.brightest + 1e-6f), 0.f, 4.f);
  }
  const float share = t_bounce_share.Load(int3(5, 0, 0)).w;
  o0 = float4(BOUNCE_LAST_STEPS(texel, BounceDiffuseAlbedo(texel) * bounce * LB.strength * ((share > 0.f) ? share : 1.f)), 0.f);
}
