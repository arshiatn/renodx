/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's (the helper's scene: ray_tracing.hpp), with the masks read at a scaled UV (rt_core Host::mask_uv_scales: the
// masked prepass's UV times a material register), and the still copies of its instanced meshes (Host::unreal) in the world part. Clip
// positions as offsets from the camera (Host::clip_relative).
#define RT_VERTICES_RELATIVE
#define RT_VERTICES_UV_SCALES
#define RT_VERTICES_WORLD_AFTER
#define RT_VERTICES_WORLD_UV
#include "../twattila/rt_vertices.cs_5_0.hlsl"
