/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// sss_lights with each listed light's cull sphere R_j (R-817 L1, Attila: the sss_bend_lights* forms read it from each
// dispatch's second entry; sss.hlsli's g_sss_light_cull 0 makes every one +inf).
#define SSS_LIGHTS_REACH
#define SSS_LIGHTS_WHOLE_LIST
#include "./sss_lights.cs_5_0.hlsl"
