/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Global Illumination through the rays (ray_tracing.hpp): the traced light averaged over frames where the camera saw the
// same surface.
#define BOUNCE_VIEW_NORMALS
#include "../twattila/rt_bounce_resolve.hlsli"
