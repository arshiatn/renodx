/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What AMD FSR Ray Regeneration's passes of ours share (rt_rrg_pack.hlsl, rt_rrg_finish.hlsl, rt_rrg_check.hlsl; R-2413).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RRG_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RRG_HLSLI_

#include "./rt_rrg_constants.h"

// A light a half float holds: from 0 to its largest, 0 for one that is not finite (one such value would stay in the
// denoiser's history).
float3 HeldLight(float3 light) { return all(isfinite(light)) ? clamp(light, 0.f, RRG_FAR) : 0.f; }

// What a light with its material is divided by before AMD's denoiser and multiplied by after it: the specular albedo AMD gets beside
// it, whose square root (`root`) is packed: "without the first surface's specular albedo" [AMD: FidelityFX SDK 2.4.0
// docs/techniques/denoising.md 5.1.1]; the floor on both sides [NV: RTXDI FullSample ShadingHelpers.hlsli:119-122,
// CompositingPass.hlsl:98-102].
float3 RrgMaterial(float3 root) { return max(root * root, 0.01f); }

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RRG_HLSLI_
