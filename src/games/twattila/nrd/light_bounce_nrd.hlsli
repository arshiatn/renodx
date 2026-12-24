/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_NRD_LIGHT_BOUNCE_NRD_HLSLI_
#define SRC_GAMES_TWATTILA_NRD_LIGHT_BOUNCE_NRD_HLSLI_

// The view depth of a texel without a surface: past NRD's denoising range (nrd_settings.hpp NRD_DENOISING_RANGE), as the helper's
// (rt_nrd_front.hlsl).
static const float SKY_VIEW_Z = 1.0e7f;

#endif  // SRC_GAMES_TWATTILA_NRD_LIGHT_BOUNCE_NRD_HLSLI_
