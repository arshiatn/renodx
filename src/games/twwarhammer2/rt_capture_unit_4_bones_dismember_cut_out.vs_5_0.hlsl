/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// rt_capture_unit_4_bones_dismember with the UV (TEXCOORD1, o2.xy: what its pixel shaders' alpha test reads): a 0x407C1E30 draw whose
// pixel shader clips at its diffuse map's alpha (rt_core.hpp, SceneShader::cut_out_shader; CUT_OUT_MASKS): fur, feathers, capes, hair.
#define RT_CAPTURE_UV
#include "./rt_capture_unit_4_bones_dismember.vs_5_0.hlsl"
