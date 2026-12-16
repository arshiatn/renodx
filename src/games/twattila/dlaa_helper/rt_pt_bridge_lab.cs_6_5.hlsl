/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// U9-0's lab kernel (tests only: build.ps1 compiles it with RENODX_TW_PATH_PROBE_BUILD; the host's probe frame runs it
// with RENODX_TW_PT_BRIDGE, rt_d3d12.hpp): RTXDI ReSTIR PT's bridge (rt_rtxdi_pt_bridge.hlsli) outside the module, at
// the bounce texels (a texel a render pixel under Ray Reconstruction), b_u3d_1215 5.4 K-U9-0. NVIDIA's RTXDI-Library 3.2
// (NVIDIA RTX SDKs License) from build\downloads; this software contains source code provided by NVIDIA Corporation.
// - K (RENODX_TW_PT_BRIDGE=1, this build): the probe mode's rays (bits 8-15, 1-94 as ProbeTexel) of RTXDI's
//   GenerateInitialSamples a texel, one path each, their estimates (weightSum x targetFunction, RestirPT.md:69) written
//   in ProbeTexel's camera-ray form (rt_path.hlsli ProbeTexel), so one decoder reads both kernels: rgb the mean of the
//   rays that stayed in (a furnace ray that left the box is dropped), minus (0, 0, left marks / 64) (1 a ray that left,
//   2 after a grazing hit), w = kept rays / rays. The probe mode's furnace kinds (PROBE_FURNACE,
//   PROBE_FURNACE_REFERENCE) make every surface the furnace's (K1's closed form, U :1721), no ContactShade; the
//   camera-ray kinds run the scene's light as ProbeTexel's do (rt_path.hlsli:2440): PROBE_ESTIMATOR, _NO_CACHE and
//   PROBE_REFERENCE (no screen, no cache, PROBE_REFERENCE_BOUNCES: the bridge's HitLight gate takes PROBE_SCREEN /
//   PROBE_CACHE as PathRadiance's). K-U9-0's equivalence cells: kinds 8 and 10 against rt_path_probe_unified. Other
//   probe kinds are ProbeTexel's only.
// - Identity (RENODX_TW_PT_BRIDGE=2, -D PT_LAB_IDENTITY): one initial path a texel with the scene's light, then
//   RTXDI_ComputeHybridShift of its reservoir onto its own surface, evaluated as the temporal pass does
//   (PT\TemporalResampling.hlsli:228-245, :297-317), twice. The bounce: r its class (0 no path, 1 rcVertexLength 2,
//   2 rcVertexLength > 2: the replays, PT\HybridShift.hlsli:54-57, 3 ending at an NEE light sample, :113-118), g 1e4 x
//   the largest |shifted - stored| / max(stored, 1e-30) of the target's channels (a channel 0 on both sides reads 0),
//   b 1e4 x |Jacobian - 1|, a 1 where the second shift's target or Jacobian is not the first's bit for bit (state
//   leaking into the replay). The known answer is the identity: the stored target and Jacobian 1 (RTXDI_DEBUG's
//   retrace, PT\TemporalResampling.hlsli:270-288).
// Parameters: RTXDI's defaults (spec:rtxdi-lib@b67f61c:Source/ReSTIRPT.cpp:53-64 GetDefaultReSTIRPTReconnectionParameters;
// :66-73 the hybrid shift's from the initial sampling's), numInitialSamples 1 (FullSample Medium, UserInterface.cpp:397),
// maxBounceDepth = PT_MAX_BOUNCE_DEPTH (PATH_BOUNCES + 3) and maxRcVertexLength one more (the bridge's unit rule,
// [OURS] 25; FullSample UserInterface.cpp:396, :2274-2284). Seeds: RTXDI's per-pass seeds (Utils\RandomSamplerPerPassSeeds.hlsli:30-31), the
// texel and the frame (FullSample PT\GenerateInitialSamples.hlsl:62), a ray's index on the frame lane.
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "Rtxdi/PT/InitialSampling.hlsli"
#if defined(PT_LAB_IDENTITY)
#include "Rtxdi/PT/HybridShift.hlsli"
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
#if !defined(PT_LAB_IDENTITY)
  PathTraceTexel(id.xy);  // rt_path_probe_unified's frame (rt_path.cs_6_5.hlsl:33-34): own_sky and the radiance cache as in the twin's launches
#endif
  probe_running = true;  // ProbeKind(): the probe mode's kind (the furnace's, PATH_BOUNCES's reference depth)
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(id.xy), false);
  if (!RAB_IsSurfaceValid(surface)) {
    bounce[id.xy] = 0.f;
    return;
  }
  RTXDI_PTInitialSamplingParameters initial = (RTXDI_PTInitialSamplingParameters)0;
  initial.numInitialSamples = 1u;
  initial.maxBounceDepth = PT_MAX_BOUNCE_DEPTH;
  initial.maxRcVertexLength = initial.maxBounceDepth + 1u;
  RTXDI_PTReconnectionParameters reconnection = (RTXDI_PTReconnectionParameters)0;
  reconnection.minConnectionFootprint = 0.02f;
  reconnection.minConnectionFootprintSigma = 0.2f;
  reconnection.minPdfRoughness = 0.1f;
  reconnection.minPdfRoughnessSigma = 0.01f;
  reconnection.roughnessThreshold = 0.1f;
  reconnection.distanceThreshold = 0.f;
  reconnection.reconnectionMode = RTXDI_RESTIRPT_RECONNECTION_MODE_FOOTPRINT;
  RTXDI_PTInitialSamplingRuntimeParameters runtime = RTXDI_EmptyPTInitialSamplingRuntimeParameters();
  runtime.cameraPos = Camera();
  runtime.prevCameraPos = Camera();
  runtime.prevPrevCameraPos = Camera();
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
#if defined(PT_LAB_IDENTITY)
  const RTXDI_PathTracerRandomContext random = RTXDI_InitializePathTracerRandomContext(
      id.xy, frame, RTXDI_PT_GENERATE_INITIAL_SAMPLES_RANDOM_SEED, RTXDI_PT_GENERATE_INITIAL_SAMPLES_REPLAY_RANDOM_SEED);
  const RTXDI_PTReservoir reservoir = GenerateInitialSamples(initial, runtime, reconnection, random, surface, user_data);
  if (!(reservoir.weightSum > 0.f) || !any(reservoir.targetFunction > 0.f)) {
    bounce[id.xy] = 0.f;
    return;
  }
  RTXDI_PTHybridShiftPerFrameParameters per_frame = (RTXDI_PTHybridShiftPerFrameParameters)0;
  per_frame.maxBounceDepth = initial.maxBounceDepth;
  per_frame.maxRcVertexLength = initial.maxRcVertexLength;
  RTXDI_PTHybridShiftRuntimeParameters shift_runtime = (RTXDI_PTHybridShiftRuntimeParameters)0;
  shift_runtime.cameraPos = Camera();
  shift_runtime.prevCameraPos = Camera();
  shift_runtime.prevPrevCameraPos = Camera();
  const bool to_light = RTXDI_ConnectsToNeeLight(reservoir);
  float3 targets[2];
  float jacobians[2];
  [unroll]
  for (uint pass = 0u; pass < 2u; ++pass) {
    RAB_Surface shifted = surface;
    RTXDI_PTReservoir neighbour = reservoir;
    RAB_PathTracerUserDataSetPathType(user_data, RTXDI_PTPathTraceInvocationType_Temporal);
    RTXDI_ComputeHybridShift(shifted, neighbour, per_frame, shift_runtime, reconnection, targets[pass], jacobians[pass], user_data);
    if (!(neighbour.rcVertexLength > neighbour.pathLength) && !to_light) {
      precise const float3 shifted_target = targets[pass] * RAB_GetPTSampleTargetPdfForSurface(neighbour.translatedWorldPosition, neighbour.radiance, shifted);
      targets[pass] = shifted_target;
      if (any(targets[pass] > 0.f)) targets[pass] *= RAB_GetConservativeVisibility(shifted, neighbour.translatedWorldPosition) ? 1.f : 0.f;
    }
  }
  const float3 relative = abs(targets[0] - reservoir.targetFunction) / max(reservoir.targetFunction, 1e-30f);
  bounce[id.xy] = float4(to_light ? 3.f : ((reservoir.rcVertexLength > 2u) ? 2.f : 1.f), 1.0e4f * max(relative.r, max(relative.g, relative.b)),
                         1.0e4f * abs(jacobians[0] - 1.f),
                         (any(asuint(targets[0]) != asuint(targets[1])) || asuint(jacobians[0]) != asuint(jacobians[1])) ? 1.f : 0.f);
#else
  const uint rays = clamp((probe_mode >> 8) & 0xFFu, 1u, 94u);
  float3 sum = 0.f;
  float valid = 0.f;
  float left_marks = 0.f;
  [loop]
  for (uint ray = 0u; ray < rays; ++ray) {
    probe_left = 0u;
    probe_grazed = false;
    const RTXDI_PathTracerRandomContext random = RTXDI_InitializePathTracerRandomContext(
        id.xy, frame * 128u + ray, RTXDI_PT_GENERATE_INITIAL_SAMPLES_RANDOM_SEED, RTXDI_PT_GENERATE_INITIAL_SAMPLES_REPLAY_RANDOM_SEED);
    const RTXDI_PTReservoir reservoir = GenerateInitialSamples(initial, runtime, reconnection, random, surface, user_data);
    if (probe_left != 0u) {
      left_marks += (float)probe_left;
      continue;
    }
    sum += reservoir.weightSum * reservoir.targetFunction;
    valid += 1.f;
  }
  bounce[id.xy] = float4(sum / max(valid, 1.f) - float3(0.f, 0.f, left_marks / 64.f), valid / rays);
#endif
}
