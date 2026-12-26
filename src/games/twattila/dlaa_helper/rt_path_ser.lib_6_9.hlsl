/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's path-traced Light Bounce as a ray generation shader (DXR 1.2; Path Tracing SER, Experimental):
// rt_path.hlsli's PathTraceTexel with PATH_REORDER (shader execution reordering at every surface hit, PathRadiance).
// Built as the compute paths are: the general build, the one of one ray a texel (PATH_ONE_SAMPLE) and the one whose sample
// RTXDI's ReSTIR GI takes (GI_RTXDI too). The reflections keep their compute builds (one mirror or lobe ray a pixel:
// nothing to regroup).
// Build (build.ps1): dxc -T lib_6_9 -D OPACITY_MICROMAPS -D PATH_REORDER [-D PATH_ONE_SAMPLE [-D GI_RTXDI]] -Fh
// rt_path_ser[_one | _gi].h -Vn RT_PATH_SER[_ONE | _GI]. A value that a thread wrote to a texture is not read back past a
// reorder without [reordercoherent] and a REORDER_SCOPE barrier (hlsl-specs 0027): hold it, or do as NEE-AT's votes do
// (rt_neeat.hlsli NEEAT_VOTES).
#define PATH_ROULETTE  // rt_path.hlsli RouletteEnds
#define SMOKE_READ  // the smoke on the first ray's way, as rt_path.cs_6_5.hlsl's
#define SMOKE_LIT
#define SMOKE_LIT_BOUNCE
#include "./rt_path.hlsli"

[shader("raygeneration")]
void PathTraceRayGen() {
  fade_pixel = DispatchRaysIndex().xy;
  PathTraceTexel(DispatchRaysIndex().xy);
}
