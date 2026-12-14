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
#include "./float_grid.hlsli"
#include "./light_bounce.h"
#include "./light_bounce_geometry.hlsli"

Texture2D<float4> t_bounce : register(t41);
// Bound by the includer's game for some draws: texel (5, 0)'s w their share of the bounce (Attila's Path-Traced Ambient on
// its foliage: their ambient's scale, rt_sun.cs_5_0.hlsl); unbound reads 0: all of it.
Texture2D<float4> t_bounce_share : register(t52);
// With LB.round_apply: the light as this draw left it (the host's copy; with the game's MSAA each sample's).
#if defined(LIGHT_BOUNCE_MSAA)
Texture2DMS<float4> t_light_samples : register(t40);
#else
Texture2D<float4> t_light : register(t40);
#endif
Texture2D<float4> t_bounce_sh : register(t56);
Texture2D<float> t_bounce_zonal : register(t57);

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
// on the plane through pixel `texel`'s `position` facing `normal`: within about 20 degrees of it. The pixel's own sample
// lies on it by identity: rebuilt from depth again its position need not be `position` bit for bit (the driver may fuse
// each rebuild's mad / dp4 / div its own way), and 0 <= 0.35 x 0 then held in one draw and not in another. Only
// BounceWindowSum's texels can be the pixel's own: the window's corners are never the pixel's own texel.
bool BounceTexelOnPlane(int2 neighbour, int scale, int2 texel, float3 position, float3 normal) {
  const int2 sample_pixel = neighbour * scale + (int)LB.texel_centre;
  const float3 to_texel = BounceViewPosition(sample_pixel) - position;
  return all(sample_pixel == texel) || abs(dot(to_texel, normal)) <= 0.35f * length(to_texel);
}

// The bounce texels first..last weighed by their distance from `at` and by how close their depth is to `distance` (rgb x
// weight, weight); with `on_plane` only those on the pixel's plane (BounceTexelOnPlane). Directional: `sh` (`facing`:
// the pixel's normal turned toward the view, as the trace's).
float4 BounceWindowSum(int2 first, int2 last, float2 at, float distance, bool on_plane, int scale, int2 texel, float3 position,
                       float3 normal, float3 facing, out BounceShSum sh) {
  float4 sum = 0.f;
  sh = (BounceShSum)0;
  [loop]
  for (int y = first.y; y <= last.y; ++y) {
    [loop]
    for (int x = first.x; x <= last.x; ++x) {
      const int2 neighbour = int2(x, y);
      const float2 offset = float2(neighbour) - at;
      const float4 bounce = t_bounce.Load(int3(neighbour, 0));
      const float near = exp2(-0.25f * dot(offset, offset));
      const float similar = saturate(1.f - abs(bounce.a - distance) / (0.030001808f * distance));
      const float weight = (bounce.a > 0.f) ? (near * similar) : 0.f;
      if (!on_plane || BounceTexelOnPlane(neighbour, scale, texel, position, normal)) {
        sum += float4(bounce.rgb, 1.f) * weight;
        [branch]
        if (BOUNCE_DIRECTIONAL && weight > 0.f) {
          const float3 trace_normal = BitmaskShFacing(LoadGeometry(neighbour, 0u, 0u).normal, -position / distance);
          const float sh_weight = weight * pow(saturate(dot(trace_normal, facing)), 8.f);
          [branch]
          if (sh_weight > 0.f) {
            const float4 g_w = t_bounce_sh.Load(int3(neighbour, 0));
            const float zonal = t_bounce_zonal.Load(int3(neighbour, 0));
            const float g_squared = dot(g_w.xyz, g_w.xyz);
            const float axis_cosine = (g_squared > 0.f) ? dot(facing, g_w.xyz) * rsqrt(g_squared) : 0.f;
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

void main(float4 v0 : SV_Position0,
#if defined(LIGHT_BOUNCE_MSAA) && !defined(LIGHT_BOUNCE_PIXEL)
          uint sample_index : SV_SampleIndex,
#endif
          out float4 o0 : SV_Target0,
          out float4 o1 : SV_Target1) {
#if defined(LIGHT_BOUNCE_MSAA) && !defined(LIGHT_BOUNCE_PIXEL)
  bounce_sample = sample_index;
#endif
  const int2 texel = int2(v0.xy);
  const float3 position = BounceViewPosition(texel);
  const float distance = length(position);
  const float3 normal = BounceViewNormal(texel);
  const int scale = (int)LB.scale;
  // The texels whose pixel (where the trace took it: the block's top-left, the rays' its centre) lies within 1.5 texels
  // each way of this one: 3 a side, 4 where it falls halfway. The 3 x 3 around this pixel's texel, each at its top-left,
  // moved the rays' bounce 0.6 px toward the top-left at Half (0.8 at Quarter), the screen-space trace's 0.4 (1.2) the
  // other way (reference_suite_review I3, tools\tw\reference\census\i3_shift.py).
  const float2 at = (float2(texel) - LB.texel_centre) / scale;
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
  const bool window_planar = BounceTexelOnPlane(first, scale, texel, position, normal)
                             && BounceTexelOnPlane(int2(last.x, first.y), scale, texel, position, normal)
                             && BounceTexelOnPlane(int2(first.x, last.y), scale, texel, position, normal)
                             && BounceTexelOnPlane(last, scale, texel, position, normal);
  const float3 facing = BitmaskShFacing(normal, -position / distance);
  float4 kept = 0.f;
  BounceShSum sh = (BounceShSum)0;
  [branch]
  if (!window_planar) kept = BounceWindowSum(first, last, at, distance, true, scale, texel, position, normal, facing, sh);
  [branch]
  if (!(kept.a > 0.f)) kept = BounceWindowSum(first, last, at, distance, false, scale, texel, position, normal, facing, sh);
  float3 bounce = (kept.a > 0.f) ? (kept.rgb / kept.a) : 0.f;
  // Directional: at the pixel's normal (`facing`).
  [branch]
  if (BOUNCE_DIRECTIONAL && sh.weight > 0.f) {
    const float y0 = sh.y0 / sh.weight;
    const float4 g_w = sh.sh / sh.weight;
    // Each texel's own value at the pixel's normal; their blend pinned at their mean trace normal (each within 90 degrees
    // of the pixel's: never 0), then taken to it.
    const float sharp = y0 - g_w.w + dot(g_w.xyz, facing) + sh.zonal_at_pixel / sh.weight;
    const BitmaskShLight pinned = BitmaskShPinned(g_w.xyz, sh.zonal / sh.weight, normalize(sh.trace_normal));
    const float smooth = BitmaskShEvaluate(y0, float4(pinned.g, pinned.w), pinned.zonal, facing);
    // Against their own Y0 (the same weights: Y(n) / Y0, the design's gain), on the window's light.
    bounce *= clamp(lerp(smooth, sharp, LB.transport) / max(y0, 0.01f * sh.brightest + 1e-6f), 0.f, 4.f);
  }
  const float share = t_bounce_share.Load(int3(5, 0, 0)).w;
  // BOUNCE_APPLY_PRECISE: test builds only (B5-c's re-run, tw_apply_round; float_grid.hlsli). max(): a fusion barrier, so
  // D5 adds exactly this `added`: fxc does compile mul -> max -> add, no mad of the last product into D5's sum below.
  // [OURS: in place of `precise` (D3D11.3 22.19.2), which cost the apply +19.9 % plain / +14.1 % SH at 4K. Under
  // refactoringAllowed (22.3.2) a driver may still rewrite it into a mad: that shows as an A6 / B5-a' FAIL, never as a
  // false PASS.] The identity for `added` >= 0, which every factor is: the albedo (UNORM G-buffer channels and their
  // 1 - x in every includer), the bounce (non-negative weights and lerps of non-negative texels), the SH gain (clamped to
  // [0, 4] above), LB.strength (every host skips the draw unless > 0) and share (> 0, or 1). Its only value changes:
  // NaN -> 0, and -0 may come back +0 (D3D11.3 3.1.3.2), which makes no difference after the add.
  // CONTROL_BOUNCE_APPLY_NO_BARRIER (test builds only: R-1862's replay_precise, with CONTROL_BOUNCE_APPLY_PRECISE): the
  // official form alone, `precise` without the barrier, judged byte for byte and timed against the players' barrier.
#if defined(CONTROL_BOUNCE_APPLY_NO_BARRIER)
  BOUNCE_APPLY_PRECISE const float3 added =
      BounceDiffuseAlbedo(texel) * bounce * LB.strength * ((share > 0.f) ? share : 1.f);
#else
  BOUNCE_APPLY_PRECISE const float3 added =
      max(BounceDiffuseAlbedo(texel) * bounce * LB.strength * ((share > 0.f) ? share : 1.f), 0.f);
#endif
  o0 = float4(added, 0.f);
  // A6's export: this invocation's own `added`, the very value D5 adds below. Compiled into every build, so the judged
  // bytes are the players'. The host's contract (D3D11.3 4.1.6, 17.6, 17.15): nothing bound at RT1, or RT1 masked
  // (IndependentBlendEnable, write mask 0; a float format: an integer RT1 is unverified), and no SRC1 blend factor.
  // Total War binds the export at RT1 in pass dump frames only and masks the game's RT1..7 otherwise (light_bounce.hpp);
  // Ryse's and the UE hosts bind one target.
  o1 = float4(added, 0.f);
  // D5: the sum to nearest on the light's R11G11B10F grid (FloatGridAddSource), from the light as this draw left it.
  [branch]
  if (LB.round_apply > 0.f) {
#if defined(LIGHT_BOUNCE_MSAA) && defined(LIGHT_BOUNCE_PIXEL)
    // Fast MSAA: one output for every covered sample, exact only where the samples hold the same light; elsewhere the
    // plain add, so each sample gets exactly today's [OURS: no single output is exact for differing samples].
    uint width, height, samples;
    t_light_samples.GetDimensions(width, height, samples);
    const float3 light = t_light_samples.Load(texel, 0).rgb;
    bool same = true;
    [loop]
    for (uint index = 1u; index < samples; ++index) {
      same = same && all(t_light_samples.Load(texel, index).rgb == light);
    }
    o0.rgb = same ? FloatGridAddSource(light, added) : added;
#elif defined(LIGHT_BOUNCE_MSAA)
    o0.rgb = FloatGridAddSource(t_light_samples.Load(texel, sample_index).rgb, added);
#else
    o0.rgb = FloatGridAddSource(t_light.Load(int3(texel, 0)).rgb, added);
#endif
  }
}
