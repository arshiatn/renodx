/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's anti-aliasing shader aa_dlaa_prepare (dlaa.hpp). Rome Remastered's DLAA takes ResolveMainColor's output (FP16,
// encoded with shared.h EncodeFrame's gamma): linear from it (aa_settings' frame gamma: 2.2, or 2 with Gamma Correction Off).
#include "../twattila/aa_dlaa_prepare.cs_5_0.hlsl"
