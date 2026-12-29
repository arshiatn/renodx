/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's path-traced Light Bounce (rt_path.hlsli PathTraceTexel) as a compute shader (with DXR 1.2 its opacity
// micromap version). With -D REFLECT the reflections' pass instead (ReflectPixel, at the render pixels).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_path.h -Vn RT_PATH; -D REFLECT -Vn RT_REFLECT; with -T cs_6_9
// -D OPACITY_MICROMAPS the _omm variants.
// The Light Bounce's paths alone (rt_path.hlsli RouletteEnds).
#if !defined(REFLECT) && !defined(PATH_PROBE) && !defined(UNIFIED_PT)
#define PATH_ROULETTE
#endif
// The smoke on the first ray's way (rt_smoke_rays.hlsli SmokeAlong): the Light Bounce's paths (their probe build for the tests too: the
// light it keeps has its way's haze and smoke, nobody lays them on later) and the reflections; flames, and what
// glows in a picture, in the reflections of smooth surfaces alone (ReflectPixel): their torches light the scene already [NV: Quake II RTX
// f2526e9 indirect_lighting.rgen:237-244: effects for the specular bounce ray alone, their lights are sampled beside them; RTXDI
// FullSample BrdfRayTracing.hlsl:206-209].
#if defined(PATH_ROULETTE) || defined(REFLECT) || (defined(PATH_PROBE) && !defined(UNIFIED_PT))
#define SMOKE_READ
#define SMOKE_LIT
#endif
#include "./rt_path.hlsli"
// Radiance Cache Updates at 32,768 (SHARC_UPDATE and SHARC_QUERY): the cache's own paths run in this dispatch too.
#if SHARC_UPDATE && SHARC_QUERY
#include "./rt_sharc_update.hlsli"
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex
#if defined(PATH_SUB_SAMPLING)
          , uint3 group : SV_GroupID
#endif
) {
#if defined(UNSEEN_IN_GROUP) && !defined(MUTANT_D2_SLOT_UNSET)
  group_slot = index;
#endif
#if SHARC_UPDATE && SHARC_QUERY
  if (SharcOnePassThread(id.xy)) return;
#endif
  fade_pixel = id.xy;
#if defined(REFLECT)
  ReflectPixel(id.xy);
#elif defined(PATH_PROBE)
  PathTraceTexel(id.xy);
  ProbeTexel(id.xy);
#elif defined(PATH_SUB_SAMPLING)
  // A group's 64 threads in one line, the launch of RTXPT's ray generation shader [NV: AdaptiveSampling.cpp:98-107].
  PathTraceTexel(SubSampled() ? uint2(group.x * 64u + index, group.y) : id.xy);
#else
  PathTraceTexel(id.xy);
#endif
}
