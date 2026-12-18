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
// -D OPACITY_MICROMAPS the _omm variants. With -D SHARC_COMBINED (and SHARC_QUERY=1 SHARC_UPDATE=1: rt_path_sharc_combined
// and its twins) Remix Medium's update and query in one dispatch: the first sharc_update_rows rows trace the update grid's
// paths, laid out linearly (index = y x bounce_width + x), the rows after them the texels' paths; the rows are a multiple
// of the 8-row group, so no group holds both [RX: sharc_update_grid.slangh:119-135; rtx_spatially_hashed_radiance_cache.cpp
// :229-255]. Its queries read the last frame's resolve (the resolve runs after this dispatch, .h:73-76).
#include "./rt_path.hlsli"
#if defined(SHARC_COMBINED)
#include "./rt_sharc_update.hlsli"
#endif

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
void main(uint3 id : SV_DispatchThreadID) {
#if defined(REFLECT)
  ReflectPixel(id.xy);
#elif defined(REFLECT_RESERVOIR)
  ReflectReservoirTexel(id.xy);
#elif defined(REUSE)
  ReuseTexel(id.xy);
#elif defined(PATH_PROBE)
  PathTraceTexel(id.xy);
  ProbeTexel(id.xy);
#elif defined(SHARC_COMBINED)
  if (id.y < sharc_update_rows) {
    const uint index = id.y * bounce_width + id.x;
    if (id.x < bounce_width && index < sharc_update_width * sharc_update_height) {
      SharcUpdatePath(SharcUpdateTexel(uint2(index % sharc_update_width, index / sharc_update_width)));
    }
  } else {
    PathTraceTexel(uint2(id.x, id.y - sharc_update_rows));
  }
#else
  PathTraceTexel(id.xy);
#endif
}
#endif
