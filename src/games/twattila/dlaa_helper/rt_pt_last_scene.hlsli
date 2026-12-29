/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The temporal pass's move of a path between two frames, with last frame's scene (-D PT_BODY_POINTS=3; R-2735): Falcor's option for
// moving scenes, both of its halves (Falcor@759aad0:Source/Modules/ReSTIRPathTracing: ReSTIRPathTracing.cpp:128-129
// temporalUpdateForDynamicScene; Falcor's licence, written for our scene, not copied). RTXDI-Library 3.2's temporal resampling calls
// it in place of its own shift and its own end (rt_pt_temporal.hlsl); the library's files stay as they are (NVIDIA RTX SDKs License;
// build\downloads). This software contains source code provided by NVIDIA Corporation.
//  - The light a kept point sends is traced anew in today's scene (Shift.slang:172-180).
//  - The way back is asked in last frame's scene: its rays, its places of the bodies, its lamps (TemporalResampling.cs.slang:147-148,
//    :184; Shift.slang:174, :385, :397-407). The kept path's own is its stored target (Shift.slang:68).
// Without PT_LAST_SCENE neither: today's light on today's scene alone would hide less than it loses.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_LAST_SCENE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_LAST_SCENE_HLSLI_

#include "Rtxdi/PT/HybridShift.hlsli"

static float3 pt_kept_target;        // last frame's path's target as last frame stored it
static float pt_kept_jacobian;       // its move's to today
static RTXDI_PTReservoir pt_before;  // the chosen path before the way back changed it
static bool pt_put_back = false;

// The library's shift, and between its steps what a path that ends at a light of its own has to look up again. Falcor's order: the way
// to the point first, no ray for the light where that is closed.
void PtShift(inout RAB_Surface surface, inout RTXDI_PTReservoir path, RTXDI_PTHybridShiftPerFrameParameters frame_parameters,
             RTXDI_PTHybridShiftRuntimeParameters parameters, RTXDI_PTReconnectionParameters reconnection, inout float3 target, inout float jacobian,
             inout RAB_PathTracerUserData user_data
#if defined(PT_POINT_VALUES)
             ,
             bool light_anew
#endif
) {
  const bool on_triangle = path.body.w != 0u && path.weightSum > 0.f;
#if defined(PT_POINT_VALUES)
  PtShiftToPoint(surface, path, frame_parameters, parameters, reconnection, target, jacobian, user_data, light_anew);
  if (!light_anew) return;
  if (on_triangle) {
    PT_NOTE(light_anew, path.radiance)
#else
  RAB_Surface point_surface = RAB_EmptySurface();
  float2 light_point = 0.f;
  float light_odds = 0.f;
  if (on_triangle) {
    PtTakePoint(path, point_surface);
    if (path.light < PT_LIGHT_GONE) light_point = PtLightPoint(path, light_odds);
    PtTurnToLight(path, point_surface, light_point);
  }
  RTXDI_ComputeHybridShift(surface, path, frame_parameters, parameters, reconnection, target, jacobian, user_data);
  if (on_triangle) {
    if (jacobian > 0.f && any(target > 0.f)) {
      PtLightAnew(path, point_surface, light_point, light_odds);
      PT_NOTE(light_anew, path.radiance)
    } else {
      path.radiance = 0.f;
    }
#endif
  } else if (path.rcVertexLength == path.pathLength && !RTXDI_ConnectsToNeeLight(path)) {
    // The sky is the point (HybridShiftTraceRays.slang:301-308, branch 1): read again, as the ray that left brought it, no ray.
    const float3 direction = PtSkyVertexDirection(path.translatedWorldPosition, surface);
    path.radiance = PtSkyToward(surface, direction);
    if (!RAB_IsSurfaceValid(surface)) path.radiance = PtLeavingPart(path.radiance, direction, RAB_SurfaceEvaluateBrdfPdf(surface, direction));
  }
}

// The chosen path as last frame's scene had it: its triangle, its light's number. False: last frame could not have made it.
bool PtToLastFrame(inout RTXDI_PTReservoir path) {
  if (path.body.w == 0u) {
    if (path.rcVertexLength != path.pathLength || !RTXDI_ConnectsToNeeLight(path)) return true;
    // The lamp is the point: the library loads it by the number in its radiance.
    const int lamp = RAB_TranslateLightIndex(RTXDI_SampledLightData_GetLightIndex(RTXDI_GetSampledLightData(path)), true);
    path.radiance.y = asfloat(RTXDI_LightIndexToLightData(lamp));
    return lamp != -1;
  }
  if ((path.body.w & PT_BODY_NEW) != 0u) return false;
  path.body.x = BodyLast(path.body.x);
  if (path.body.x >= BODY_STILL) return false;
#if !defined(MUTANT_NEW_LIGHT_TODAY)  // tests only: today's number asked of last frame's list
  if (path.light < PT_LIGHT_GONE) {
    const int light = RAB_TranslateLightIndex(path.light, true);
    if (light == -1) return false;
    path.light = (uint)light;
  }
#endif
  const float area = path.body_area;
  RAB_Surface point_surface;
  if (!PtTakePoint(path, point_surface)) return false;
  path.partialJacobian *= path.body_area / area;
  return true;
}

// The rays, places and lamps from here on are last frame's; `path` as it was is kept for PtTemporalEnd.
void PtAskLastFrame(RTXDI_PTReservoir path) {
  pt_before = path;
  pt_put_back = true;
  // Nothing built anew since the last frame: its scene is today's [NV: Falcor@759aad0:Source/Falcor/Scene/Scene.cpp:3888-3892 hands out today's
  // top level then], by today's records and rows, from today's eye. The path's light has last frame's number even so.
#if defined(MUTANT_LIGHTS_WITH_SCENE)
  pt_last_lights = !BODIES_SAME_SCENE;  // tests only: that number asked of today's list
#else
  pt_last_lights = true;
#endif
  pt_asks_last = !BODIES_SAME_SCENE;
#if !defined(MUTANT_LAST_STEP_0)
  if (history_step.w != 0.f) pt_lights_step = history_step.xyz;
  if (pt_asks_last && trace_step.w != 0.f) pt_last_step = trace_step.xyz;
#endif
}

void PtTemporalShift(inout RAB_Surface surface, inout RTXDI_PTReservoir path, RTXDI_PTHybridShiftPerFrameParameters frame_parameters,
                     RTXDI_PTHybridShiftRuntimeParameters parameters, RTXDI_PTReconnectionParameters reconnection, inout float3 target, inout float jacobian,
                     inout RAB_PathTracerUserData user_data) {
  if (!parameters.isPrevFrame) {
    PT_NOTE(path, path)
  }
#if defined(PT_POINT_VALUES)
  // The same steps as below round one call: every further one is a path tracer with all the materials' code more in this program.
  const bool last_scene = (g_Const.flags & PT_LAST_SCENE) != 0u;
  bool stands = true;
  if (!parameters.isPrevFrame) {
    pt_kept_target = path.targetFunction;
  } else if (last_scene) {
    target = 0.f;
    jacobian = 0.f;
    if (!(path.weightSum > 0.f)) return;
#if !defined(LAB_KEPT_WAY_TRACED)
    if (pt_chosen_kept) {
      pt_way_back_known = true;
      target = pt_kept_target;
      jacobian = 1.f / pt_kept_jacobian;
      return;
    }
#endif
    PtAskLastFrame(path);
    PT_NOTE(last_receiver, surface)
    stands = PtToLastFrame(path);
  }
  if (stands) PtShift(surface, path, frame_parameters, parameters, reconnection, target, jacobian, user_data, last_scene);
  if (!parameters.isPrevFrame) {
    pt_kept_jacobian = jacobian;
  } else {
    PT_NOTE(way_back_jacobian, jacobian)
  }
#else
  if ((g_Const.flags & PT_LAST_SCENE) == 0u) {
    RTXDI_ComputeHybridShift(surface, path, frame_parameters, parameters, reconnection, target, jacobian, user_data);
    return;
  }
  if (!parameters.isPrevFrame) {
    pt_kept_target = path.targetFunction;
    PtShift(surface, path, frame_parameters, parameters, reconnection, target, jacobian, user_data);
    pt_kept_jacobian = jacobian;
    return;
  }
  target = 0.f;
  jacobian = 0.f;
  if (!(path.weightSum > 0.f)) return;
#if !defined(LAB_KEPT_WAY_TRACED)
  if (pt_chosen_kept) {
    pt_way_back_known = true;
    target = pt_kept_target;
    jacobian = 1.f / pt_kept_jacobian;
    return;
  }
#endif
  PtAskLastFrame(path);
  PT_NOTE(last_receiver, surface)
  if (PtToLastFrame(path)) PtShift(surface, path, frame_parameters, parameters, reconnection, target, jacobian, user_data);
  PT_NOTE(way_back_jacobian, jacobian)
#endif
}

void PtTemporalEnd(inout RTXDI_PTReservoir reservoir, float numerator, float denominator) {
  if (pt_put_back) reservoir = pt_before;
  PT_NOTE(way_back, numerator)
  pt_asks_last = false;
  pt_last_lights = false;
  pt_way_back_known = false;
  RTXDI_FinalizePTResampling(reservoir, numerator, denominator);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_LAST_SCENE_HLSLI_
