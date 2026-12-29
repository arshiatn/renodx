/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Light Bounce's paths as a ray generation shader (DXR 1.2; the row Shader Execution Reordering): rt_path.hlsli's PathTraceTexel with
// PATH_REORDER, a sort at every surface a path meets (rt_scene.hlsli PATH_SORT). build.ps1 DxcSorted compiles it for each compute build of
// the paths, with that build's own defines. The reflections keep their compute builds [NV: RTXPT's own reflection pass does not sort,
// Rtxpt/Shaders/IntroSample/RTReflections.hlsl:82]. A value that a thread wrote to a texture is not read back past a reorder without
// [reordercoherent] and a REORDER_SCOPE barrier (hlsl-specs 0027): hold it, or do as NEE-AT's votes do (rt_neeat.hlsli NEEAT_VOTES).
#define PATH_ROULETTE  // rt_path.hlsli RouletteEnds
#define SMOKE_READ  // the smoke on the first ray's way, as rt_path.cs_6_5.hlsl's
#define SMOKE_LIT
#include "./rt_path.hlsli"
#if SHARC_UPDATE && SHARC_QUERY  // as rt_path.cs_6_5.hlsl's
#include "./rt_sharc_update.hlsli"
#endif

[shader("raygeneration")]
void SortedRayGen() {
#if SHARC_UPDATE && SHARC_QUERY
  uint2 id = DispatchRaysIndex().xy;
  if (SharcOnePassThread(id)) return;
  fade_pixel = id;
  PathTraceTexel(id);
#else
  fade_pixel = DispatchRaysIndex().xy;
  PathTraceTexel(DispatchRaysIndex().xy);
#endif
}
