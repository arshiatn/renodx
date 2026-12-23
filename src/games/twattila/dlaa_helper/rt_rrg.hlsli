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

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RRG_HLSLI_
