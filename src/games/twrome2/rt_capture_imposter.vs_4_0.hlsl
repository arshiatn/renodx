/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's sprite soldiers turned to the sun (imposter vs30_main): Rome II's A5EA617C and its sm41 twin 40551D07 are
// Attila's 1B9E7692 but for the pass-through o7 (TEXCOORD2.xyz here, xy and POSITION2.w there), which the capture
// doesn't read: the same card and UV.
#define RT_CAPTURE_NO_FALLEN_BIT
#include "../twattila/rt_capture_imposter.vs_4_0.hlsl"
