/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_LIGHT_BOUNCE_OVERLAY_HLSLI_
#define SRC_GAMES_TWATTILA_LIGHT_BOUNCE_OVERLAY_HLSLI_

// Light Bounce (Experimental): the campaign's painted overlay (rivers, borders). The last block of the game's standard sun draw
// (directionallight.hlsl) lays it over ALL light of the draw, its ambient included, on the ground alone:
//   out = L x (1 - w) + (L x a + painted) x w = L x (1 - w x (1 - a)) + ...,
// a the overlay's alpha (1: nothing painted), w its weight. What is added after that draw keeps the same share
// (light_bounce_apply.hlsli BOUNCE_LAST_STEPS), else rivers show the land's light under them.

// Where the overlay holds a place of the world: from straight above, as the game projects it.
float2 BounceOverlayUv(float3 world, float4x4 view_projection) {
  const float4 clip = mul(float4(world.x, 0.f, world.z, 1.f), view_projection);
  return clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
}

// BOUNCE_OVERLAY: whose block, set by the game's light_bounce_apply wrapper.
#if defined(BOUNCE_OVERLAY)
#define BOUNCE_OVERLAY_ATTILA 1      // C64DB947; Thrones' 1B10DDD8
#define BOUNCE_OVERLAY_ROME2 2       // 340CBE9D
#define BOUNCE_OVERLAY_WARHAMMER 3   // CF0C5118
#define BOUNCE_OVERLAY_WARHAMMER2 4  // 1AB80044
#define BOUNCE_OVERLAY_TROY 5        // 049C3CFB

// The sun draw's own (SunDraw::overlay_slot), bound by light_bounce.hpp while the pixel's draw has one.
Texture2D<float4> t_overlay : register(t53);
SamplerState s_overlay : register(s15);
cbuffer bounce_overlay : register(b8) {  // directional_light_PS
  float4x4 overlay_view_projection : packoffset(c0);
  float overlay_render_under_0 : packoffset(c4);  // Warhammer II's and Troy's alone
}

// 0: the pixel's draw has none; 1: read whole; 2: below 100 % render scale the game drew it into the view's part of a texture of
// the display's size or a halving of it (view_share.hpp RegionRead, which gives the game's own read the same factor).
#if !defined(BOUNCE_OVERLAY_READ)
#define BOUNCE_OVERLAY_READ LB.last_steps
#endif

float BounceShareUnderOverlay(int2 texel) {
  float kept = 1.f;
  [branch]
  if (BOUNCE_OVERLAY_READ != 0.f) {
    const float flags = BounceLoad(gbuffer_constants, texel).a;
    const uint bits = uint(flags * 255.f + 0.5f);
    const float3 world = BouncePositionAt(texel, BounceDepth(texel), inv_view_projection);
#if BOUNCE_OVERLAY == BOUNCE_OVERLAY_ATTILA
    const float weight = ((bits & 1u) != 0u && world.y > 0.001f) ? 1.f : 0.f;
#elif BOUNCE_OVERLAY == BOUNCE_OVERLAY_ROME2
    const float weight = (flags > 0.f && !(world.y < 0.f)) ? 1.f : 0.f;
#elif BOUNCE_OVERLAY == BOUNCE_OVERLAY_WARHAMMER
    const float weight = ((bits & 16u) != 0u && !(world.y < -0.1f)) ? 1.f : 0.f;
#else
    const bool ground = (bits & 144u) == 16u && (world.y > -0.1f || overlay_render_under_0 != 0.f);
#if BOUNCE_OVERLAY == BOUNCE_OVERLAY_WARHAMMER2
    // Less on slopes: its world normal's y, the first angle's sine.
    const float weight = ground ? saturate(sin(BounceLoad(gbuffer_normal, texel).x * 3.14159265f - 1.57079633f)) : 0.f;
#else
    const float weight = ground ? 1.f : 0.f;
#endif
#endif
    const float2 uv = BounceOverlayUv(world, overlay_view_projection);
    float2 share = 1.f;
    if (BOUNCE_OVERLAY_READ == 2.f) share = g_viewport_dimensions.xy / BounceTextureSize(gbuffer_depth);
    // The level of detail, too, is each game's.
#if BOUNCE_OVERLAY == BOUNCE_OVERLAY_ATTILA || BOUNCE_OVERLAY == BOUNCE_OVERLAY_ROME2
    const float alpha = t_overlay.SampleLevel(s_overlay, uv * share, uv.y).a;
#elif BOUNCE_OVERLAY == BOUNCE_OVERLAY_WARHAMMER
    const float alpha = t_overlay.SampleLevel(s_overlay, uv * share, 0.f).a;
#elif BOUNCE_OVERLAY == BOUNCE_OVERLAY_WARHAMMER2
    const float alpha = t_overlay.Sample(s_overlay, uv * share).a;
#else
    const float read = t_overlay.Sample(s_overlay, uv * share).a;
    const float alpha = (any(uv < 0.f) || any(uv > 1.f)) ? 1.f : read;  // nothing painted past its edge
#endif
    kept = 1.f - weight * (1.f - alpha);
  }
  return kept;
}

#define BOUNCE_LAST_STEPS(texel, added) ((added) * BounceShareUnderOverlay(texel))
#endif

#endif  // SRC_GAMES_TWATTILA_LIGHT_BOUNCE_OVERLAY_HLSLI_
