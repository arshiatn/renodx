/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): the trace with the published reach (light_bounce_trace_screen_reach.ps_5_0.hlsl) as NRD's input
// (nrd_d3d11.hpp). A pixel shader: CMakeLists.txt takes it by its name's end.
#pragma warning(disable : 3557)  // light_bounce_geometry.hlsli LoadGeometry at level 0: its loop runs 0 times (/WX here)
#define LIGHT_BOUNCE_SCREEN_REACH
#define LIGHT_BOUNCE_NRD
// Attila's depth buffer is cleared to 1 (standard z).
#define BOUNCE_SKY_DEPTH 1.f
#include "../light_bounce_trace.ps_5_0.hlsl"
