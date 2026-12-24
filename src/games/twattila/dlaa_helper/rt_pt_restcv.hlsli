/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The estimators (this file and the PT_RESTCV lines of rt_pt_pair_temporal.hlsl, rt_pt_pair_spatial.hlsl and rt_pt_final.hlsl) are a changed
 * port of ReSTCV: "Spatio-Temporal Control Variates with ReSTIR for Real-Time Rendering", Zhong Shi, Cunhao Wu, Lifan Wu, Kun Xu,
 * SIGGRAPH Conference Papers 2026, https://doi.org/10.1145/3799902.3811113. Its own lines (https://github.com/Hercier/ReSTCV, commit
 * 2fa972eca) are licensed under CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/); changed: written for RTXDI's reservoirs and
 * for neighbours in pairs, whose moves are read instead of traced again. What it is built on is under this licence:
 *
 * Copyright (c) 2020, NVIDIA CORPORATION. All rights reserved.
 * Copyright (c) 2022, Daqi Lin. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions
 * are met:
 *   * Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
 *   * Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in
 *     the documentation and/or other materials provided with the distribution.
 *   * Neither the name of NVIDIA CORPORATION nor the names of its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 * OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
 * OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
 * EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

// ReSTCV beside the ReSTIR PT module's neighbours in pairs (row P-1, a test arm; -D PT_RESTCV): each pixel keeps a colour F beside its
// reservoir. A new path brings its whole light; last frame's F and the partners' are taken over with what the kept paths say about
// the difference of the two surfaces (a path moved from there to here adds its light here and takes away its light there).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_RESTCV_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_RESTCV_HLSLI_

// Where a frame has the shine, F is two colours, matte and shine, by the same weights and one ratio: every part of F is a path's light, and
// each goes to the two as the lobes of the surface it is worked out for take it (PtParts), so matte F + shine F = F. [OURS OP-367: the game takes
// the light as two pictures, and the authors keep one colour; their release splits the kept path by its first lobe, for NRD alone]
#if defined(PT_MATTE)
#define PT_RESTCV_PARTS 1
#else
#define PT_RESTCV_PARTS 2
#endif

// Two slices a colour with fixed jobs, like the reservoirs' slots 0 and 1: 0 this frame's (rt_pt_initial.hlsl: the new path's whole light, then
// rt_pt_pair_temporal.hlsl: F after last frame's), 1 F after the neighbours, which the next frame reads as last frame's; without
// their pass (the Fast preset) rt_pt_final.hlsl copies slice 0 there. No swap: F
// and the reservoir it is corrected with are of the same moment. The shine's are 2 and 3; 3 is also where the neighbours' pass leaves the
// shine of all the paths it weighed (PT_COLOUR without ReSTCV) for the final pass.
RWStructuredBuffer<float3> pt_restcv : register(u163);
uint PtRestcvPlace(uint2 pixel, uint slice) { return (slice * bounce_height + pixel.y) * bounce_width + pixel.x; }

// A part's channel that is no number counts 0, its count stays. src: ReSTCV PathReservoir.slang:365, :300.
float3 PtRestcvFinite(float3 part) { return select(isfinite(part), part, (float3)0.f); }

// The own F's weight beside the partners', one number a frame (rt_pt_host.hpp NextPtRestcvWeight), in the library's spare word.
#define PT_RESTCV_OWN_WEIGHT asfloat(g_Const.restirPT.bufferIndices.pad2)

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_RESTCV_HLSLI_
