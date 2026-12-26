/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): what Warhammer III's sun draw (directionallight.hlsl) does to its light at the end: its colour
// matrix, the fog of war, on the campaign map the painted overlay. light_bounce_apply.hlsli adds light after that draw and does the
// same to it. All of it is linear in the light, so out(light + added) = out(light) + BounceLastSteps(added). The draw's own constants,
// textures and samplers are still bound: LB.last_steps says where (SunDraw::last_steps).
#include "../twattila/light_bounce_overlay.hlsli"

cbuffer directional_light_PS : register(b4) {
  float4x4 g_overlay_view_projection : packoffset(c0);
  float g_overlay_view_render_under_0 : packoffset(c4);
  float4x4 g_saturation_matrix : packoffset(c9);
}
cbuffer shared_fog_of_war_PS : register(b5) {
  float g_fog_of_war_blend : packoffset(c0.x);
  float g_fog_of_war_brightness : packoffset(c0.z);
  float g_fog_of_war_saturation : packoffset(c0.w);
}
// LB.last_steps 1 (9EAD8951, F0E2D5EC): the fog's mask at t12, its red 1 where the player's units see.
// LB.last_steps 2 (24F97B7B, CCEF2C1E): the painted overlay at t12, the mask at t13.
Texture2D<float4> t_mask_or_overlay : register(t12);
Texture2D<float4> t_mask : register(t13);
SamplerState s_mask_or_overlay : register(s3);
SamplerState s_mask : register(s4);

float3 BounceLastSteps(int2 texel, float3 added) {
  [branch]
  if (LB.last_steps != 0.f) {
    const uint flags = uint(round(BounceLoad(gbuffer_material, texel).w * 255.f));
    // The matrix's fourth column is an offset, which the light has taken already: 0 here.
    if (LB.last_steps == 2.f || (flags & 96u) == 0u) added = mul(float4(added, 0.f), g_saturation_matrix).xyz;

    const float3 world = BouncePositionAt(texel, BounceDepth(texel), inv_view_projection);
    float2 map = world.xz * (1.f / 2048.f) + 0.5f;
    map.y = 1.f - map.y;
    float seen;
    [branch]
    if (LB.last_steps == 2.f) {
      seen = t_mask.SampleLevel(s_mask, map, 0.f).x;
    } else {
      seen = t_mask_or_overlay.SampleLevel(s_mask_or_overlay, map, 0.f).x;
    }
    const float2 inside = min(map, 1.f - map);  // no fog at the map's edge, all of it from 1/20 inward
    const float hidden = saturate(min(inside.x, inside.y) * 20.f) * (1.f - seen) * g_fog_of_war_blend;
    const float luminance = dot(added, float3(0.2126f, 0.7152f, 0.0722f));
    added = lerp(added, (luminance + g_fog_of_war_saturation * (added - luminance)) * g_fog_of_war_brightness, hidden);

    [branch]
    if (LB.last_steps == 2.f && (flags & 224u) == 32u) {
      // Here the overlay's alpha is the cover (0: nothing painted); less on slopes.
      const float up = normalize(mul(BounceViewNormal(texel), (float3x3)inv_view)).y;
      const float weight = (g_overlay_view_render_under_0 != 0.f || world.y > -0.1f) ? saturate(up) : 0.f;
      added *= 1.f - weight * t_mask_or_overlay.Sample(s_mask_or_overlay, BounceOverlayUv(world, g_overlay_view_projection)).a;
    }
  }
  return added;
}
#define BOUNCE_LAST_STEPS(texel, added) BounceLastSteps(texel, added)
