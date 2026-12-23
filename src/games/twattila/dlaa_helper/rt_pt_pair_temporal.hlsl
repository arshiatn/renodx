/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module's neighbours in pairs, their own pass over time in rt_pt_temporal.hlsl's place (R-2560, a test arm): each
// pixel's new path and the one its surface kept last frame, each weighed by how well the other frame could have found it (weights
// inside the pick, where RTXDI's temporal pass corrects the picked path afterwards). So both paths are moved every frame, the kept
// one here and the new one to last frame's surface, each with the shadow ray of its joint. After NVIDIA Falcor's
// ReSTIRPathTracing (BSD-3, rt_pt_pair.hlsli's notice): TemporalResampling.cs.slang:170-287 (without splatting and lens),
// Shift.slang:59-76, PathReservoir.slang:454-524, commit 759aad03. The search for last frame's surface, the count's cut, the moves,
// the firefly test and the store are rt_pt_temporal.hlsl's, by RTXDI-Library 3.2 (NVIDIA RTX SDKs License; build\downloads). This
// software contains source code provided by NVIDIA Corporation.
// PT_RESTCV: the pixel's colour F over time beside the pick, from the same two moves (rt_pt_restcv.hlsli, whose notice holds here too).
#if defined(PT_BODY_POINTS)
#define PT_LAST_NUMBERS  // as rt_pt_temporal.hlsl
#endif
#include "./rt_rtxdi_pt_bridge.hlsli"
#include "./rt_pt_boiling.hlsli"
#include "Rtxdi/PT/BoilingFilter.hlsli"
#include "Rtxdi/PT/Decorrelation.hlsli"
#include "Rtxdi/PT/DuplicationMap.hlsli"
#include "Rtxdi/PT/TemporalResampling.hlsli"
#include "Rtxdi/Utils/RandomSamplerPerPassSeeds.hlsli"

#if defined(PT_RESTCV_TEST)
// Tests only, three a pixel: the kept path here x its density change and its share; the new one there and its; where the kept one
// was (x, y), its count after the cut, and 1.
RWStructuredBuffer<float4> pt_restcv_rows : register(u162);
#endif

// The target function of `path` moved to `surface`, the move's density change in `jacobian`; `path` takes its own density there.
// The surface is a copy: RTXDI's move leaves it at the path's last hit before the joint. A path without weight moves nothing
// (Falcor's Shift.slang:159).
float3 PtMoveOverTime(RAB_Surface surface, RTXDI_PTHybridShiftRuntimeParameters way, uint path_type, inout RTXDI_PTReservoir path, out float jacobian) {
  jacobian = 0.f;
  if (path.weightSum == 0.f) return 0.f;
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
  RAB_PathTracerUserDataSetPathType(user_data, path_type);
  float3 target = 1.f;
  const bool joins = ShouldEvaluateTemporalReconnection(path);
  RTXDI_ComputeHybridShift(surface, path, g_Const.restirPT.hybridShift, way, g_Const.restirPT.reconnection, target, jacobian, user_data);
  if (joins) EvaluateReconnection(g_Const.restirPT.hybridShift, target, surface, path, true);
  return target;
}

[numthreads(RTXDI_BOILING_FILTER_GROUP_SIZE, RTXDI_BOILING_FILTER_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint2 local_index : SV_GroupThreadID) {
  const RTXDI_ReservoirBufferParameters buffer = g_Const.restirPT.reservoirBuffer;
  const RTXDI_PTBufferIndices slots = g_Const.restirPT.bufferIndices;
  const RTXDI_PTTemporalResamplingParameters settings = g_Const.restirPT.temporalResampling;
  RTXDI_PTReservoir kept = RTXDI_EmptyPTReservoir();
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  // Every thread of a group goes on to the firefly test's barrier.
  if (RAB_IsSurfaceValid(surface)) {
#if defined(PT_LAST_NUMBERS)
    pt_today = surface;
    pt_today_moved = SurfaceMoved(pixel, surface);
#endif
    const RTXDI_PTReservoir own = RTXDI_LoadPTReservoir(buffer, pixel, slots.initialPathTracerOutputBufferIndex);
    RTXDI_RandomSamplerState random = RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_TEMPORAL_RESAMPLING_RANDOM_SEED);
    const float3 motion = PtMotion(pixel, surface.position, surface.view_depth);
    const int2 last_pixel = int2(round(float2(pixel) + motion.xy));
    RAB_Surface last_surface = RAB_EmptySurface();
    RTXDI_PTReservoir last = RTXDI_EmptyPTReservoir();
    bool found = FindTemporalNeighbor(settings, g_Const.runtime, buffer, slots, random, int2(pixel), last_pixel, surface,
                                      RAB_GetSurfaceLinearDepth(surface) + motion.z, last_surface, last);
    float own_share = 1.f;
#if defined(PT_RESTCV_TEST)
    pt_restcv_rows[(pixel.y * bounce_width + pixel.x) * 3u + 2u] = 0.f;
#endif
    if (found) {
#if defined(PT_RESTCV)
      const uint2 last_place = uint2(pt_last_place);
#endif
      // RTXDI's shorter history where many pixels hold the same path. Falcor's form has the same, off as released.
      // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/TemporalResampling.hlsli:457-466.
      int history = settings.maxHistoryLength;
      if (settings.duplicationBasedHistoryReduction && settings.historyReductionStrength > 0.f) {
        const float copies = saturate(float(RAB_GetDuplicationMapCount(last_pixel)) / 288.f);
        history = max(1, int(lerp(float(history), 1.f, pow(copies, 0.1f * exp2(3.f - 6.f * settings.historyReductionStrength)))));
      }
#if defined(MUTANT_TIME_UNCUT_COUNT)
      const float uncut = last.M;
#endif
      found = ValidateTemporalNeighbor(settings, last, surface, last_surface, history);
      if (found) {
        RTXDI_PTTemporalResamplingRuntimeParameters parameters = RTXDI_EmptyPTTemporalResamplingRuntimeParameters();
        PT_SET_EYES(parameters)
        RTXDI_PTReservoir own_moved = own;
        float own_jacobian;
        const float3 own_target_there = PtMoveOverTime(last_surface, BuildHSRInverseShiftParams(parameters), RTXDI_PTPathTraceInvocationType_TemporalInverse, own_moved, own_jacobian);
        const float own_there = RTXDI_Luminance(own_target_there) * own_jacobian;
#if defined(MUTANT_TIME_UNCUT_COUNT)
        const float last_count = uncut;  // tests only, a fault of the wiring: the history's count from before its cut
#else
        const float last_count = last.M;
#endif
#if !defined(MUTANT_TIME_OWN_WHOLE)  // tests only: the new path counts whole beside the kept one
        if (own_there > 0.f) own_share = 1.f - own_there * last_count / (own_there * last_count + RTXDI_Luminance(own.targetFunction) * own.M);
#endif
        const float last_density = RTXDI_Luminance(last.targetFunction) * last.M;
#if defined(PT_RESTCV)
        const float3 last_target_there = last.targetFunction;
#endif
        float last_jacobian;
        const float3 last_target_here = PtMoveOverTime(surface, BuildHSRShiftParams(parameters), RTXDI_PTPathTraceInvocationType_Temporal, last, last_jacobian);
        const float last_share = last_density / (last_density + last_jacobian * RTXDI_Luminance(last_target_here) * own.M);
        RTXDI_InternalSimplePTResample(kept, last, RTXDI_GetNextRandom(random), last_target_here, last.weightSum * last_jacobian * last_share, last.M);
#if defined(PT_RESTCV)
        // Last frame's colour with its kept path's light there taken away and brought here, and the new path the other way round,
        // each by its share; the counts weigh old and new. Without a history the new path's whole light stands.
        // src: ReSTCV TemporalReuse.cs.slang:243-275, :318; whether a move brought light: PathReservoir.slang:327-332.
#if defined(MUTANT_RESTCV_NO_WAY_BACK)
        const float own_share_there = 0.f;  // tests only
#else
        const float own_share_there = (own_there > 0.f) ? own_share : 0.f;
#endif
        const float last_light = RTXDI_Luminance(last_target_here) * last_jacobian * last.weightSum;
        const bool last_moved = !isnan(last_light) && last_light != 0.f;
        const float last_share_here = (last_moved && isfinite(last_share)) ? last_share : 0.f;
        const float last_share_there = last_moved ? last_share_here : 1.f;
        const float3 last_colour = pt_restcv[PtRestcvPlace(last_place, 1u)];
        const uint place = PtRestcvPlace(pixel, 0u);
        const float3 own_part = own.M * pt_restcv[place] + last.M * own.weightSum * (own_share * own.targetFunction - own_share_there * own_target_there * own_jacobian);
        const float3 last_part = last.M * (last_colour + last.weightSum * (last_share_here * last_target_here * last_jacobian - last_share_there * last_target_there));
        pt_restcv[place] = (PtRestcvFinite(own_part) + PtRestcvFinite(last_part)) / (own.M + last.M);
#if defined(PT_RESTCV_TEST)
        const uint row = (pixel.y * bounce_width + pixel.x) * 3u;
        pt_restcv_rows[row] = float4(last_target_here * last_jacobian, last_share_here);
        pt_restcv_rows[row + 1u] = float4(own_target_there * own_jacobian, own_share);
        pt_restcv_rows[row + 2u] = float4(last_place, last.M, 1.f);
#endif
#endif
      }
    }
    RTXDI_InternalSimplePTResample(kept, own, RTXDI_GetNextRandom(random), own.targetFunction, own.weightSum * own_share, own.M);
#if defined(PT_PAIR_STRICT)
    // Tests only: as in rt_pt_pair_spatial.hlsl.
    precise const float strict_sum = kept.weightSum;
    kept.weightSum = strict_sum;
#endif
    RTXDI_FinalizePTResampling(kept, 1.f, RTXDI_Luminance(kept.targetFunction));
    if (settings.duplicationBasedHistoryReduction) RTXDI_SetShouldBoostSpatialSamples(kept, !found);
  }
  if (g_Const.restirPT.boilingFilter.enableBoilingFilter) {
    RTXDI_PTBoilingFilter(local_index, g_Const.restirPT.boilingFilter.boilingFilterStrength, kept);
  }
  if (RTXDI_PTNeedsDuplicationInputs(slots.temporalResamplingOutputBufferIndex, g_Const.restirPT)) {
    RTXDI_PTStoreDuplicationInputs(pixel, kept);
  }
  RTXDI_StorePTReservoir(kept, buffer, pixel, slots.temporalResamplingOutputBufferIndex);
}
