/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// SHaRC Radiance Cache's resolve (rt_sharc.hlsli: compiled with NVIDIA's SHaRC 1.8.3 headers, not part of this file): a
// thread per entry merges this frame's update with the frames before it (at most sharc_frames), entries left without
// samples for sharc_stale_frames go. The last camera (SHaRC blends a voxel's adjacent level after a move) is the
// last update's, the host's sharc_last_camera [NV: SHARC AGENTS.md:297-303; RTXPT Rtxpt\Sharc\SharcIntegration.cpp:242-253];
// until SHARC_NUMBERS_IN_B3 (rt_camera.hlsli) last frame's, from its view-projection: where its x, y and w are 0.
// Build (build.ps1, with SHaRC): dxc -T cs_6_9 -D OPACITY_MICROMAPS -D SHARC -enable-16bit-types -Fh rt_sharc_resolve.h
// -Vn RT_SHARC_RESOLVE.
#include "./rt_path.hlsli"

// 256 threads a group, RTXPT's [NV: RTXPT Rtxpt\Shaders\Libraries\SHaRC\SharcResolve.hlsl:17-19]: 2^22 / 64 would be
// 65,536 groups, past D3D12's 65,535 a dimension. The 2^21 control keeps 64. rt_d3d12.hpp SHARC_RESOLVE_THREADS.
#if defined(CONTROL_SHARC_ENTRIES_21)
[numthreads(64, 1, 1)]
#else
[numthreads(256, 1, 1)]
#endif
void main(uint3 id : SV_DispatchThreadID) {
#if defined(SHARC_NUMBERS_IN_B3)
  const float3 previous_camera = sharc_last_camera;
#else
  float3 previous_camera = Camera();
  if ((path_flags & PATH_HISTORY_VALID) != 0u) {
    // The 3 x 3 of rows 0, 1 and 3 inverted (its cofactors' columns over its determinant).
    const float3 row0 = previous_view_projection[0].xyz;
    const float3 row1 = previous_view_projection[1].xyz;
    const float3 row3 = previous_view_projection[3].xyz;
    const float3 cofactor0 = cross(row1, row3);
    const float3 cofactor1 = cross(row3, row0);
    const float3 cofactor2 = cross(row0, row1);
    const float determinant = dot(row0, cofactor0);
    if (abs(determinant) > 1e-12f) {
      previous_camera = mul(transpose(float3x3(cofactor0, cofactor1, cofactor2)),
                            -float3(previous_view_projection[0].w, previous_view_projection[1].w, previous_view_projection[3].w))
                        / determinant;
    }
  }
#endif
  SharcResolveParameters resolve;
  resolve.cameraPositionPrev = previous_camera;
  resolve.accumulationFrameNum = sharc_frames;
  resolve.responsiveFrameNum = sharc_frames;  // read with responsive lighting only (off)
  resolve.staleFrameNumMax = sharc_stale_frames;
  resolve.frameIndex = frame;
  SharcResolveEntry(id.x, Sharc(), resolve);
}
