/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// SHaRC Radiance Cache's resolve (rt_sharc.hlsli: compiled with NVIDIA's SHaRC 1.8.3 headers, not part of this file): a
// thread per entry merges this frame's update with the frames before it (at most sharc_frames), entries left without
// samples for sharc_stale_frames go. The last camera (SHaRC blends a voxel's adjacent level after a move) is the
// last update's, the host's sharc_last_camera [NV: SHARC AGENTS.md:297-303; RTXPT Rtxpt\Sharc\SharcIntegration.cpp:242-253].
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
  SharcResolveParameters resolve;
  resolve.cameraPositionPrev = sharc_last_camera;
  resolve.accumulationFrameNum = sharc_frames;
  resolve.responsiveFrameNum = sharc_frames;  // read with responsive lighting only (off)
  resolve.staleFrameNumMax = sharc_stale_frames;
  resolve.frameIndex = frame;
  SharcResolveEntry(id.x, Sharc(), resolve);
}
