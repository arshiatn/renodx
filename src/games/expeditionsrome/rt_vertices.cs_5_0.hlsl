/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing shader rt_vertices (twattila/rt_core.hpp; Expeditions' ray_tracing.hpp), with the masks read at a
// tiled UV (rt_core Host::mask_uv_scales).
#define RT_VERTICES_UV_SCALES
#include "../twattila/rt_vertices.cs_5_0.hlsl"
