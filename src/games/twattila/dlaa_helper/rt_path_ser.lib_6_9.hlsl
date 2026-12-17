/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path Tracing SER (DXR 1.2, Experimental): rt_path.hlsli's kernels as ray generation shaders, each with PATH_REORDER
// (shader execution reordering at every surface hit, PathRadiance) and built as its compute build is (R-1966, RTXPT 1.9.0's
// form: every path's hit after its first scatter is reordered, PathTracerSample.hlsl:145-156): the paths (PathTraceTexel:
// the general build, the one of one ray a texel, with SHaRC and the test rows too), the reflections (ReflectPixel, REFLECT:
// with REFLECT_ONE_SAMPLE and Grazing-Angle's) and Own ReSTIR's reservoirs (ReflectReservoirTexel, REFLECT_RESERVOIR), all of
// which trace their paths through PathRadiance. The reflection filter traces nothing and stays compute.
// Build (build.ps1): dxc -T lib_6_9 -D OPACITY_MICROMAPS -D PATH_REORDER [the compute build's defines] -Fh rt_*_ser*.h.
#include "./rt_path.hlsli"

#if defined(REFLECT)
[shader("raygeneration")]
void ReflectRayGen() {
  ReflectPixel(DispatchRaysIndex().xy);
}
#elif defined(REFLECT_RESERVOIR)
[shader("raygeneration")]
void ReflectReservoirRayGen() {
  ReflectReservoirTexel(DispatchRaysIndex().xy);
}
#else
[shader("raygeneration")]
void PathTraceRayGen() {
  PathTraceTexel(DispatchRaysIndex().xy);
}
#endif
