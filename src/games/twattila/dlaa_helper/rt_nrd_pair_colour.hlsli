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

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_PAIR_COLOUR_HLSLI_
