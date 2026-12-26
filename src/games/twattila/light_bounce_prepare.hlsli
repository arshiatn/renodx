/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental), pass 1 of 3 (light_bounce.hpp): what the trace samples, at its resolution (full, half,
// quarter or eighth): each texel's light, the mean of its scale x scale pixels (a sample sees the light around it, not
// one pixel's: less noise; R11G11B10), and its top-left pixel's depth buffer value and normal in one 8-byte texel (one
// small fetch per sample: the trace rebuilds the position, BounceViewPositionAt). Multi-Bounce: the last frame's bounce there (light_bounce_history.hlsli) x its diffuse albedo added to its
// light, so bounced light bounces again over the frames (each bounce x albedo x what it sees: it settles, as strength
// does not take part). Drawn once a frame with the addon's full-screen triangle. Game-neutral: the includer defines
// first (its light_bounce.hlsli, reading the G-buffer light_bounce.hpp binds at t42-t45 and the camera at b11):
//   float BounceDepth(int2 texel)            its depth buffer value
//   float3 BounceViewPositionAt(int2 texel, float depth)  the view-space position there (nothing there: none or huge)
//   float3 BounceViewNormal(int2 texel)     the view-space normal there
//   float3 BounceDiffuseAlbedo(int2 texel)  its diffuse colour
//   float3 BouncePrevious(float3 position)  that position in the last frame (light_bounce_trace.hlsli)
// and, where it defines BOUNCE_DIFFUSE_BOUND (LB.diffuse_light's light):
//   float3 BounceDiffuseBound(int2 texel)   the most diffuse light the game's sun draw gives that pixel
// and, where the light buffer holds the sky already, BOUNCE_SKY_DEPTH, the depth buffer value where nothing is drawn: a texel's
// light is then the mean of its block's surfaces alone, wherever in the block they are (the rays' hits read it for any of its pixels).
// The samples are the surfaces' light (Therrien, Levesque and Gilet 2023, Algorithm 1 lines 20-23; NVIDIA's minify takes one texel's,
// DeepGBufferRadiosity_minify.pix:50), the sky comes through the open sectors: with it in the mean, crowns and roofs before the sky sent
// out 1.3 to 1.6 times their light at Quarter. [NVIDIA's first level has the G-buffer's size: no block there. The same rule, the sky
// left out of a block's mean: Skyrim Community Shaders' radianceDisocc.cs.hlsl LoadSurfaceRadiance; GPL-3.0-or-later, the place alone
// is named, none of its text is here.]
// Directional Light Bounce: the normal the mean of the block's on the top-left's surface (bitmask_sh.hlsli
// BitmaskShBlockNormal), so the texel's light is traced where its pixels face on average.
// Only where the host builds it (light_bounce.h): included in every host, it moved Expeditions: Rome's prepare code.
#if defined(LIGHT_BOUNCE_DIRECTIONAL)
#include "./bitmask_sh.hlsli"
#endif
#include "./light_bounce.h"
#include "./light_bounce_history.hlsli"
#include "./stored_float.hlsli"

// LIGHT_BOUNCE_LIGHT_KEPT (light_bounce_keep): the light alone, after the frame's first standard sun draw, for the next frame's trace.
// LIGHT_BOUNCE_LIGHT_MOVED (light_bounce_prepare_moved, before the first sun draw): t40 is that kept light of the last frame, at the
// place each texel had then: the four texels and weights of its history (light_bounce_history.hlsli), as three.js r188 (MIT) moves last
// frame's picture once before its march, each texel tested by its depth (BounceLightTaps). No texel of that depth: no light, its sectors
// stay covered (as SSRT3 reads them).
// LIGHT_BOUNCE_MASK (light_bounce_prepare_mask, beside it): the geometry alone, for a march that takes no light.
Texture2D<float4> t_light : register(t40);  // a copy of the light buffer as the game's sun light left it
#if defined(BOUNCE_OWN_MOTION)
#define PREPARED_NORMAL(texel) BounceViewNormal((texel) * scale)
#endif

#if defined(LIGHT_BOUNCE_LIGHT_KEPT)
void main(float4 v0 : SV_Position0, out float4 o0 : SV_Target0) {
#elif defined(LIGHT_BOUNCE_MASK)
void main(float4 v0 : SV_Position0, out uint2 o1 : SV_Target1) {
#else
void main(float4 v0 : SV_Position0, out float4 o0 : SV_Target0, out uint2 o1 : SV_Target1) {
#endif
  const int scale = (int)LB.scale;
  const int2 texel = int2(v0.xy) * scale;
#if defined(LIGHT_BOUNCE_LIGHT_MOVED)
  float3 light = 0.f;
  uint light_width, light_height;
  gbuffer_depth.GetDimensions(light_width, light_height);
  const int2 light_last = int2(light_width, light_height) - 1;
#else
  // A size no multiple of the scale: the last texels' pixels past the buffer read black (a darker last row or column).
  uint light_width, light_height;
  t_light.GetDimensions(light_width, light_height);
  const int2 light_last = int2(light_width, light_height) - 1;
  float3 light = 0.f;
#if defined(BOUNCE_SKY_DEPTH)
  float3 sky_light = 0.f;
  float surfaces = 0.f;
#endif
  [loop]
  for (int y = 0; y < scale; ++y) {
    [loop]
    for (int x = 0; x < scale; ++x) {
      const int2 pixel = min(texel + int2(x, y), light_last);
      float3 pixel_light = t_light.Load(int3(pixel, 0)).rgb;
      // A broken pixel of the game's light gives none: the levels would spread it and the histories keep it [NV: NRD.hlsli:829-833,
      // the inputs' sanitize].
      if (!all(isfinite(pixel_light))) pixel_light = 0.f;
#if defined(BOUNCE_DIFFUSE_BOUND)
      // The light a surface sends every way (Therrien, Levesque and Gilet 2023, 4.3: the light buffer of the direct
      // lighting); the game's holds the specular toward the camera too, not toward the texels it lights [OURS: no
      // diffuse-only buffer to read, so each pixel's light at most its diffuse's bound: R-687].
      [branch]
      if (LB.diffuse_light > 0.f) pixel_light = min(pixel_light, BounceDiffuseBound(pixel));
#endif
#if defined(BOUNCE_SKY_DEPTH)
      const bool sky = BounceDepth(pixel) == BOUNCE_SKY_DEPTH;
      sky_light += sky ? pixel_light : 0.f;
      surfaces += sky ? 0.f : 1.f;
      if (sky) pixel_light = 0.f;
#endif
      light += pixel_light;
    }
  }
#if defined(BOUNCE_SKY_DEPTH)
  light = (surfaces > 0.f) ? (light / surfaces) : (sky_light / (scale * scale));
#else
  light /= scale * scale;
#endif
#endif
#if defined(LIGHT_BOUNCE_LIGHT_KEPT)
  o0 = NearestHalf(float4(light, 0.f));
#else
  const float depth = BounceDepth(texel);
#if !defined(LIGHT_BOUNCE_MASK)
  const float3 position = BounceViewPositionAt(texel, depth);
#if defined(LIGHT_BOUNCE_LIGHT_MOVED)
  [branch]
  if (LB.light_known > 0.f) {
    const int2 moved_texel = int2(v0.xy);
    const BounceTaps moved =
        BounceLightTaps(BounceTapsAt(texel, depth, position, BounceViewNormal(texel), BOUNCE_MEAN_NORMAL(PREPARED_NORMAL, moved_texel)));
    [unroll]
    for (uint tap = 0u; tap < 4u; ++tap) {
      light += t_light.Load(int3(moved.base + int2(tap & 1u, tap >> 1), 0)).rgb * moved.weights[tap];
    }
    light = (moved.sum > 0.010001455f) ? light / moved.sum : 0.f;
  }
#endif
  [branch]
  if (LB.bounces > 0.f) {
#if defined(BOUNCE_OWN_MOTION)
    const int2 trace_texel = int2(v0.xy);
    float4 history_sh;
    float history_zonal;
    const BounceTaps taps =
        BounceLightTaps(BounceTapsAt(texel, depth, position, BounceViewNormal(texel), BOUNCE_MEAN_NORMAL(PREPARED_NORMAL, trace_texel)));
    float4 history = BounceHistory(taps, false, history_sh, history_zonal);
    // Its share below by the distance alone, as before the material was asked: by the strict weight every blade beside one of the four that
    // showed the ground lost a part of its second bounce (a fifth to a half of it over a meadow, new texels in each frame).
    history.a = dot(taps.placed, 1.f);
#else
    const float4 history = BounceHistory(position);
#endif
    [flatten]
    if (history.a > 0.010001455f) light += BounceDiffuseAlbedo(texel) * history.rgb * (LB.bounces * saturate(2.f * history.a));
  }
  o0 = float4(NearestR11G11B10(light), 0.f);
#endif

  // The normal octahedron-encoded, 16 bits per axis.
  float3 normal = BounceViewNormal(texel);
#if defined(LIGHT_BOUNCE_DIRECTIONAL)
  [branch]
  if (BOUNCE_DIRECTIONAL) {
    BitmaskShBlock block = (BitmaskShBlock)0;
    [loop]
    for (int row = 0; row < scale; ++row) {
      [loop]
      for (int column = 0; column < scale; ++column) {
        const int2 pixel = min(texel + int2(column, row), light_last);
        BitmaskShBlockAdd(block, BounceViewPositionAt(pixel, BounceDepth(pixel)), BounceViewNormal(pixel));
      }
    }
    normal = BitmaskShBlockNormal(block);
  }
#endif
  float2 octahedron = normal.xy / (abs(normal.x) + abs(normal.y) + abs(normal.z));
  if (normal.z < 0.f) octahedron = (1.f - abs(octahedron.yx)) * ((octahedron >= 0.f) ? 1.f : -1.f);
  const uint2 encoded = uint2(round(saturate(octahedron * 0.5f + 0.5f) * 65535.f));
  o1 = uint2(asuint(depth), encoded.x | (encoded.y << 16));
#endif
}
