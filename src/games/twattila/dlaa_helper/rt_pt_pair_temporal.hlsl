/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module's neighbours in pairs, their own pass over time in rt_pt_temporal.hlsl's place (R-2560, a test arm): each
// pixel's new path and the one its surface kept last frame, each weighed by how well the other frame could have found it (weights
// inside the pick, where RTXDI's temporal pass corrects the picked path afterwards). So both paths are moved every frame, the kept
// one here and back again and the new one to last frame's surface, each with the shadow ray of its joint. After NVIDIA Falcor's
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
// Tests only, four a pixel: the kept path here x its density change and its share; the new one there and its; where the kept one
// was (x, y), its count after the cut, and 1; what the kept one is asked to be worth there x its density change here.
RWStructuredBuffer<float4> pt_restcv_rows : register(u162);
#endif

// The target function of `path` moved to `surface`, the move's density change in `jacobian`; `path` takes its own density there.
// The surface is a copy: RTXDI's move leaves it at the path's last hit before the joint. A path without weight moves nothing
// (Falcor's Shift.slang:159).
// `user_data` holds the moved path's first segment, for its hit distance.
float3 PtMoveOverTime(RAB_Surface surface, RTXDI_PTHybridShiftRuntimeParameters way, uint path_type, inout RTXDI_PTReservoir path, out float jacobian, out RAB_PathTracerUserData user_data) {
  jacobian = 0.f;
  user_data = (RAB_PathTracerUserData)0;
  if (path.weightSum == 0.f) return 0.f;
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
    bool took_last = false;
    RAB_PathTracerUserData moved = (RAB_PathTracerUserData)0;
#if defined(PT_RESTCV_TEST)
    pt_restcv_rows[(pixel.y * bounce_width + pixel.x) * 4u + 2u] = 0.f;
#endif
    if (found) {
#if defined(PT_RESTCV)
      const uint2 last_place = uint2(pt_last_place);
      // What last frame's colour counts: at most the history's length. RTXDI's cut by copies below is for the paths: many pixels with the
      // same path know little, but their colours still hold every path that came before; and a count that follows the copies follows the light.
      // src: ReSTCV TemporalReuse.cs.slang:151, :285-318.
      float colour_count = min(last.M, (float)settings.maxHistoryLength);
#endif
      // RTXDI's shorter history where many pixels hold the same path. Falcor's form has the same, off as released.
      // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/TemporalResampling.hlsli:407-415.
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
#if defined(MUTANT_RESTCV_CUT_COUNT)
        colour_count = last.M;  // tests only: the paths' count, cut by copies, for the colour too
#endif
        RTXDI_PTTemporalResamplingRuntimeParameters parameters = RTXDI_EmptyPTTemporalResamplingRuntimeParameters();
        PT_SET_EYES(parameters)
        RAB_PathTracerUserData way_back;
        RTXDI_PTReservoir own_moved = own;
        float own_jacobian;
        const float3 own_target_there = PtMoveOverTime(last_surface, BuildHSRInverseShiftParams(parameters), RTXDI_PTPathTraceInvocationType_TemporalInverse, own_moved, own_jacobian, way_back);
        const float own_there = RTXDI_Luminance(own_target_there) * own_jacobian;
#if defined(MUTANT_TIME_UNCUT_COUNT)
        const float last_count = uncut;  // tests only, a fault of the wiring: the history's count from before its cut
#else
        const float last_count = last.M;
#endif
#if !defined(MUTANT_TIME_OWN_WHOLE)  // tests only: the new path counts whole beside the kept one
        if (own_there > 0.f) own_share = 1.f - own_there * last_count / (own_there * last_count + RTXDI_Luminance(own.targetFunction) * own.M);
#endif
#if defined(CONTROL_TIME_STORED_VALUE)
        const float last_there = RTXDI_Luminance(last.targetFunction);  // tests only: Falcor's letter, the value from when it was last kept
#endif
#if defined(PT_RESTCV)
        // What last frame's colour holds of the kept path: its value from THEN, whatever its share asks below. Taken away with today's value,
        // the light of a torch that went out would stay in the colour and fade over the history's 20 frames.
        // src: ReSTCV TemporalReuse.cs.slang:264 (neighborReservoir, :231).
        float3 last_target_there = last.targetFunction;
        const RTXDI_PTReservoir last_then = last;
#endif
        float last_jacobian;
        const float3 last_target_here = PtMoveOverTime(surface, BuildHSRShiftParams(parameters), RTXDI_PTPathTraceInvocationType_Temporal, last, last_jacobian, moved);
        const float last_here = RTXDI_Luminance(last_target_here);
        float last_share = 0.f;
#if defined(PT_RESTCV_TEST)
        float3 last_asked = 0.f;
#endif
        if (last_jacobian * last_here > 0.f) {
#if defined(CONTROL_TIME_STORED_VALUE)
          last_share = last_there * last.M / (last_there * last.M + last_jacobian * last_here * own.M);
#else
          // What the kept path is worth at last frame's surface, asked again as the new path's above: the shares of one path add up to 1
          // only where both ask the same scene. RTXDI's way (its `pi`); Falcor's stored value is right while a hit keeps its colour, and
          // here that comes from cells written anew each frame.
          // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/TemporalResampling.hlsli:346-359.
          RTXDI_PTReservoir last_back = last;
          float back_jacobian;
          const float3 last_target_back = PtMoveOverTime(last_surface, BuildHSRInverseShiftParams(parameters), RTXDI_PTPathTraceInvocationType_TemporalInverse, last_back, back_jacobian, way_back);
          const float last_there = RTXDI_Luminance(last_target_back) * back_jacobian;
          last_share = last_there * last.M / (last_there * last.M + last_here * own.M);
#if defined(PT_RESTCV_TEST)
          last_asked = last_target_back * (back_jacobian * last_jacobian);
#endif
#endif
        }
#if defined(MUTANT_RESTCV_TAKES_TODAYS)
        // Tests only, the fault said above: today's value also where the path's light is out and its share asks nothing.
        if (last_jacobian > 0.f) {
          RTXDI_PTReservoir last_today = last;
          float today_jacobian;
          last_target_there = PtMoveOverTime(last_surface, BuildHSRInverseShiftParams(parameters), RTXDI_PTPathTraceInvocationType_TemporalInverse, last_today, today_jacobian, way_back);
          last_target_there *= today_jacobian * last_jacobian;
        }
#endif
        took_last = RTXDI_InternalSimplePTResample(kept, last, RTXDI_GetNextRandom(random), last_target_here, last.weightSum * last_jacobian * last_share, last.M);
#if defined(PT_RESTCV)
        // Last frame's colour with its kept path's light there taken away and brought here, and the new path the other way round,
        // each by its share; the counts weigh old and new. Without a history the new path's whole light stands.
        // src: ReSTCV TemporalReuse.cs.slang:243-275, :318; whether a move brought light: PathReservoir.slang:327-332. A kept path without a
        // share (no light here, or none there today) is taken away whole: the new path stands for no part of it then.
        // With the shine two colours, each path's light split at the surface it is worked out for.
#if defined(MUTANT_RESTCV_NO_WAY_BACK)
        const float own_share_there = 0.f;  // tests only
#else
        const float own_share_there = (own_there > 0.f) ? own_share : 0.f;
#endif
        const float last_share_here = isfinite(last_share) ? last_share : 0.f;
        const float last_share_there = (last_share_here > 0.f) ? last_share_here : 1.f;
        float3 own_here[PT_RESTCV_PARTS];
        float3 own_back[PT_RESTCV_PARTS];
        float3 last_moved[PT_RESTCV_PARTS];
        float3 last_kept[PT_RESTCV_PARTS];
        PtParts(surface, own, own.targetFunction, own_here);
        PtParts(last_surface, own, own_target_there, own_back);
        PtParts(surface, last_then, last_target_here, last_moved);
        PtParts(last_surface, last_then, last_target_there, last_kept);
        float3 parts[PT_RESTCV_PARTS] = (float3[PT_RESTCV_PARTS])0;
        [unroll]
        for (uint part = 0u; part < PT_RESTCV_PARTS; ++part) {
          const float3 last_colour = pt_restcv[PtRestcvPlace(last_place, 2u * part + 1u)];
          const float3 own_part = own.M * pt_restcv[PtRestcvPlace(pixel, 2u * part)] + colour_count * own.weightSum * (own_share * own_here[part] - own_share_there * own_back[part] * own_jacobian);
          const float3 last_part = colour_count * (last_colour + last.weightSum * (last_share_here * last_moved[part] * last_jacobian - last_share_there * last_kept[part]));
          parts[part] = (PtRestcvFinite(own_part) + PtRestcvFinite(last_part)) / (own.M + colour_count);
        }
        PtPartsOnto(surface, parts);
        [unroll]
        for (uint slice = 0u; slice < PT_RESTCV_PARTS; ++slice) pt_restcv[PtRestcvPlace(pixel, 2u * slice)] = parts[slice];
#if defined(PT_RESTCV_TEST)
        const uint row = (pixel.y * bounce_width + pixel.x) * 4u;
        pt_restcv_rows[row] = float4(last_target_here * last_jacobian, last_share_here);
        pt_restcv_rows[row + 1u] = float4(own_target_there * own_jacobian, own_share);
        pt_restcv_rows[row + 2u] = float4(last_place, last.M, 1.f);
        pt_restcv_rows[row + 3u] = float4(last_asked, 0.f);
#endif
#endif
      }
    }
    if (RTXDI_InternalSimplePTResample(kept, own, RTXDI_GetNextRandom(random), own.targetFunction, own.weightSum * own_share, own.M)) took_last = false;
#if defined(PT_PAIR_STRICT)
    // Tests only: as in rt_pt_pair_spatial.hlsl.
    precise const float strict_sum = kept.weightSum;
    kept.weightSum = strict_sum;
#endif
    RTXDI_FinalizePTResampling(kept, 1.f, RTXDI_Luminance(kept.targetFunction));
#if !defined(MUTANT_DISTANCE_OF_THE_DRAW)
    if (PT_SHINE_ON && took_last) specular_hit_distance[pixel] = PtMovedDistance(surface, kept, moved);  // as rt_pt_temporal.hlsl
#endif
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
