/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The one colour the pair's shine is divided by (rt_nrd_front.hlsl) and multiplied with again (rt_nrd_finish.hlsl): the torches' and the
// paths' shine are one sum. Behind rt_di_store.hlsli with TW_POINT_LIGHT_PARTS.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_PAIR_COLOUR_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_PAIR_COLOUR_HLSLI_

#include "./rt_lobe_material.hlsli"

// `coded_f0`: the guide's (dlaa_bridge.h Shared::specular_f0). The torches' own colour where they lit the pixel: their raw shine was divided by it
// [NV: RTXDI FullSample fdbd9b3 ShadingHelpers.hlsli:119-122, CompositingPass.hlsl:101].
float3 PairShineColour(bool torches, TwPointLightSurface surface, float3 coded_f0) {
  const bool modelled = surface.model == TW_POINT_LIGHT_SLM || surface.model == TW_POINT_LIGHT_SKIN;
  return (torches && modelled) ? TwPointLightShineColour(surface) : max(0.01f, LobeF0(coded_f0));
}

// Behind a mirror the denoiser gets the surface seen in it, matte light and shine apart, and the finish gives back both with that surface's
// colours, finished, in the shine's place [NV: RTXDI FullSample fdbd9b3 PT/FinalShading.hlsl:118-175, CompositingPass.hlsl:55-64, :98-106. OURS: the
// place alone; and one number on both sides of each colour, where hers divides the shine by one F0 and multiplies it by another].
static const float PAIR_MIRRORED = -0.5f;  // in the w of the mirrors' motion, behind the front: such a pixel. No frame's stamp

// rt_pt_psr.hlsli's two colours.
float3 PairSeenColour(uint packed) { return float3(packed & 2047u, (packed >> 11) & 2047u, packed >> 22) / float3(2047.f, 2047.f, 1023.f); }
uint PairPackedColour(float3 colour) {
  const uint3 steps = uint3(saturate(colour) * float3(2047.f, 2047.f, 1023.f) + 0.5f);
  return steps.r | (steps.g << 11) | (steps.b << 22);
}

// The share of the light from `light` that the seen surface sends to `view` by its matte lobe [NV: ShadingHelpers.hlsli:29-35 EvaluateBrdfPT, by the
// first surface's own view: FinalShading.hlsl:154-161]. Where neither lobe sends any, 0, as without a direction (:163-167).
float3 PairMatteShare(float3 normal, float roughness, float3 matte_colour, float3 f0, float3 view, float3 light) {
  const float3 helper = (abs(normal.y) < 0.999f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f);
  const float3 tangent = normalize(cross(helper, normal));
  const float3x3 basis = float3x3(tangent, cross(normal, tangent), normal);
  const float alpha = max(roughness, 0.03f) * max(roughness, 0.03f);  // [NV: RAB_Material.hlsli:19 kMinRoughness]
  const float3 matte = matte_colour * (saturate(dot(normal, light)) * (1.f / 3.14159265f));
  const float3 both = matte + MaterialShine(mul(basis, view), mul(basis, light), alpha, f0);
  return select(both > 0.f, matte / max(both, 1e-12f), 0.f);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_PAIR_COLOUR_HLSLI_
