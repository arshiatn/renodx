/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// rt_capture_rigid_default with the UV (TEXCOORD1, o2.xy: what its pixel shaders' alpha test reads): a 0x6B25B4D2 draw whose
// pixel shader clips at its diffuse map's alpha (rt_core.hpp, SceneShader::cut_out_shader; CUT_OUT_MASKS): shields, props.
#define RT_CAPTURE_UV
#include "./rt_capture_rigid_default.vs_5_0.hlsl"
