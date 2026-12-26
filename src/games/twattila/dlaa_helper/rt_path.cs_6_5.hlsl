/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's path-traced Light Bounce (rt_path.hlsli PathTraceTexel) as a compute shader (with DXR 1.2 its opacity
// micromap version). With -D REFLECT the reflections' pass instead (ReflectPixel, at the render pixels); with -D REUSE
// ReSTIR GI's spatial reuse (ReuseTexel); with -D REFLECT_RESERVOIR Own ReSTIR's reservoirs (ReflectReservoirTexel); with
// -D REUSE_BOIL the boiling filter on ReSTIR GI's reservoirs (BoilTexel; -I RTXDI-Library's Include); the reference
// build's RTXDI GI contest with -D REUSE_RTXDI_PACK (RtxdiPackTexel) and -D REUSE -D REUSE_RTXDI (ReuseTexel with RTXDI's).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_path.h -Vn RT_PATH; -D REFLECT -Vn RT_REFLECT; with -T cs_6_9
// -D OPACITY_MICROMAPS the _omm variants.
// The Light Bounce's paths alone (rt_path.hlsli RouletteEnds).
#if !defined(REFLECT) && !defined(REFLECT_RESERVOIR) && !defined(REUSE) && !defined(REUSE_BOIL) && !defined(REUSE_RTXDI_PACK) && !defined(PATH_PROBE) \
    && !defined(UNIFIED_PT)
#define PATH_ROULETTE
#endif
// The smoke on the first ray's way (rt_smoke_rays.hlsli SmokeAlong): the Light Bounce's paths, the reflections and Own ReSTIR's
// reservoirs; flames, and what glows in a picture, in the reflections of smooth surfaces alone (ReflectPixel): their torches light the
// scene already [NV: Quake II RTX f2526e9 indirect_lighting.rgen:237-244: effects for the specular bounce ray alone, their lights are
// sampled beside them; RTXDI FullSample BrdfRayTracing.hlsl:206-209].
#if defined(PATH_ROULETTE) || defined(REFLECT) || defined(REFLECT_RESERVOIR)
#define SMOKE_READ
#define SMOKE_LIT
#endif
// The older reuse asks what the smoke on its chosen sample's way lets through (rt_path.hlsli SmokeLeft; flames: none). Not the unified
// mode's: its paths bring no smoke's own light.
#if defined(REUSE) && !defined(UNIFIED_PT)
#define SMOKE_READ
#define SMOKE_FLAMES
#endif
#include "./rt_path.hlsli"

[numthreads(8, 8, 1)]
#if defined(REUSE_BOIL)
void main(uint3 id : SV_DispatchThreadID, uint3 local : SV_GroupThreadID) {
  BoilTexel(id.xy, local.xy);
}
#elif defined(REUSE_RTXDI_PACK)
void main(uint3 id : SV_DispatchThreadID) {
  RtxdiPackTexel(id.xy);
}
#else
void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
  fade_pixel = id.xy;
#if defined(UNSEEN_IN_GROUP) && !defined(MUTANT_D2_SLOT_UNSET)
  group_slot = index;
#endif
#if defined(REFLECT)
  ReflectPixel(id.xy);
#elif defined(REFLECT_RESERVOIR)
  ReflectReservoirTexel(id.xy);
#elif defined(REUSE)
  ReuseTexel(id.xy);
#elif defined(PATH_PROBE)
  PathTraceTexel(id.xy);
  ProbeTexel(id.xy);
#else
  PathTraceTexel(id.xy);
#endif
}
#endif
