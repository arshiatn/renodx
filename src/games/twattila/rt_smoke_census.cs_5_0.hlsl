/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke Shadows' weather census (rt_core.hpp, RENODX_TW_SMOKE_CENSUS, tests only): rt_smoke's particles and eligibility
// counted by weather (rt_smoke.cs_5_0.hlsl RT_SMOKE_CENSUS); it writes no vertex and takes no quad.
#define RT_SMOKE_CENSUS
#include "./rt_smoke.cs_5_0.hlsl"
