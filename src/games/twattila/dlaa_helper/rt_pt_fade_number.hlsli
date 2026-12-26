/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A path of ReSTIR PT and the things that fade (rt_scene.hlsli FadeNumber): every move of a path (over frames, to a neighbour, in pairs, in last
// frame's scene) goes through here, and its rays and those that the library or PtLightAnew asks for right behind it take the path's own
// number, also where nothing is replayed: RTXDI replays no path that is joined at its first hit (HybridShift.hlsli:54-57). The next move sets the
// next path's number. With the asking pixel's, a path that came past a thing would be asked for it again with another number, and lose light.
// Included behind the bridge and in front of the library's resampling, whose files stay as they are (NVIDIA RTX SDKs License; build/downloads).
// This software contains source code provided by NVIDIA Corporation.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_FADE_NUMBER_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_FADE_NUMBER_HLSLI_

#include "Rtxdi/PT/HybridShift.hlsli"

void PtShiftWithNumber(inout RAB_Surface surface, inout RTXDI_PTReservoir path, RTXDI_PTHybridShiftPerFrameParameters frame_parameters,
                       RTXDI_PTHybridShiftRuntimeParameters parameters, RTXDI_PTReconnectionParameters reconnection, inout float3 target,
                       inout float jacobian, inout RAB_PathTracerUserData user_data) {
  fade_number = PtFadeNumber(RTXDI_GetRngForShading(path));
  RTXDI_ComputeHybridShift(surface, path, frame_parameters, parameters, reconnection, target, jacobian, user_data);
}
#define RTXDI_ComputeHybridShift PtShiftWithNumber

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_FADE_NUMBER_HLSLI_
