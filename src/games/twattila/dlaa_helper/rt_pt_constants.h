/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's ReSTIR PT module's constants (R-1865 step P-0; root CBV b6): one layout for the shaders
// (rt_pt_common.hlsli) and the host (rt_pt_host.hpp). NVIDIA's parameter blocks come from the RTXDI-Library 3.2 headers in
// build\downloads (NVIDIA RTX SDKs License; not part of this file). This software contains source code provided by NVIDIA
// Corporation.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/GenerateInitialSamples.hlsl:58-68: the sample's
// passes take the same blocks (restirPT, runtimeParams) and three eyes from their constants.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_CONSTANTS_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_CONSTANTS_H_

#if defined(__cplusplus)
#include <array>
#include <cstddef>
#include <cstdint>

#include <Rtxdi/PT/ReSTIRPTParameters.h>

namespace twattila::dlaa_helper {
#define RT_PT_BIT    inline constexpr uint32_t
#define RT_PT_FLOAT  inline constexpr float
#define RT_PT_FLOAT4 std::array<float, 4>
#else
#include "Rtxdi/PT/ReSTIRPTParameters.h"
#define RT_PT_BIT    static const uint
#define RT_PT_FLOAT  static const float
#define RT_PT_FLOAT4 float4
#endif

// PtConstants::flags.
// PT_HISTORY: the last trace ran the module on this view, so its reservoirs, previous G-buffer and duplication maps are the
// history. Without it no pixel has a surface in the last frame and the chain starts empty.
RT_PT_BIT PT_HISTORY = 1u;
// PT_SMOOTHED_SET: this frame's smoothed duplication map is pt_smoothed[1], the last frame's pt_smoothed[0] (else swapped).
RT_PT_BIT PT_SMOOTHED_SET = 2u;
// PT_GAME_MOTION: render_motion (t16) holds this frame's motion, its objects' too (dlaa_bridge.h RT_SCENE_TRACE_MOTION).
RT_PT_BIT PT_GAME_MOTION = 4u;
// PT_GAME_DEPTH: and its z the change of the view depth, a moving thing's own too (dlaa_bridge.h RT_SCENE_MOTION_DEPTH).
RT_PT_BIT PT_GAME_DEPTH = 32768u;
// PT_PSR: the planes of what the mirrors show are there (rt_pt_psr.hlsli); PT_PSR_RESAMPLED: the reuse's moved paths write them too.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/RenderPasses/LightingPasses/LightingPasses.h:92-94 (its three switches, all on).
RT_PT_BIT PT_PSR = 8u;
RT_PT_BIT PT_PSR_RESAMPLED = 16u;
// PT_BODIES: body_map (rt_body_map.h) holds last frame's bodies by this frame's numbers and back; PT_BODIES_SAME_SCENE: nothing was built
// anew since the last trace, its numbers are this one's. Neither: every kept path on a body is gone (-D PT_BODY_POINTS builds).
RT_PT_BIT PT_BODIES = 256u;
RT_PT_BIT PT_BODIES_SAME_SCENE = 512u;
// PT_SKY_FIRST: the sky a path's first ray meets is a sample of the path, for the frame's direct light does not bring it.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/SharedShaderInclude/SharedShaderInclude/PTParameters.h:49
// sampleEnvMapOnSecondaryMiss.
RT_PT_BIT PT_SKY_FIRST = 1024u;
// PT_SKY_DIRECT: the frame's direct light brought that sky (di_sky, u182), and the last pass adds it to the paths'. Never with PT_SKY_FIRST.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/UserInterface.cpp:359-360.
RT_PT_BIT PT_SKY_DIRECT = 2048u;
// PT_LAST_SCENE (-D PT_BODY_POINTS=3): last frame's scene is bound beside today's (its top level, records and corners), so the
// temporal pass takes Falcor's option for moving scenes, both halves: the light of a kept point is traced anew, and the way back is
// asked in last frame's scene. Without it neither half.
// src: Falcor@759aad0:Source/Modules/ReSTIRPathTracing/ReSTIRPathTracing.cpp:128-129 temporalUpdateForDynamicScene.
RT_PT_BIT PT_LAST_SCENE = 8192u;
// PT_LOBES: the guides hold the surface's F0 (specular_f0, t35), so a pixel's paths carry its shine too. Without it every lobe is matte.
RT_PT_BIT PT_LOBES = 128u;
// PT_SHINE_WHOLE: the shine leaves with its Fresnel, as NVIDIA's material (dlaa_bridge.h RT_REFLECTION_MATERIAL). Without it the game
// multiplies its own strength on, so the lobe's part of it is taken out.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/FinalShading.hlsl:43-74.
RT_PT_BIT PT_SHINE_WHOLE = 4096u;
// PT_SKY_UNREAD: no pass reads own_sky this frame (rt_d3d12.hpp screen_light): neither its first ray's question nor its write.
RT_PT_BIT PT_SKY_UNREAD = 64u;
// PT_NO_CAUSTICS: behind a matte lobe a surface of a roughness up to PT_CAUSTIC_ROUGHNESS answers with its matte part alone, and no neighbour's
// path is joined at such a surface: whether it shines there goes by the path before it, which differs from pixel to pixel.
// src: Falcor@759aad0:Source/RenderPasses/PathTracer/PathTracer.h:177, PathTracer.slang:879-884, Params.slang:93 (the roughness).
RT_PT_BIT PT_NO_CAUSTICS = 65536u;

RT_PT_FLOAT PT_CAUSTIC_ROUGHNESS = 0.25f;

// PT_WATER_BENT: a path meets water as a surface, which mirrors or bends it by chance; else it goes straight through (rt_water_way.hlsli). What a
// mirror shows has the water's surface either way.
// src: RTX Remix a437ee8 rtx_options.cpp:434, :492, :514 (through it at Low, Medium and High, a surface at Ultra).
RT_PT_BIT PT_WATER_BENT = 131072u;

// The paths a pixel traces a frame: written into the shader, as NVIDIA's RTXPT writes its counts of samples, so no ray keeps a best path
// so far for a next one. src: spec:rtxpt@303b408:Rtxpt/Sample.cpp:1321-1326; the count is RTXDI's: rt_pt_host.hpp.
#if defined(TEST_PT_PATHS)  // tests only
RT_PT_BIT PT_INITIAL_SAMPLES = TEST_PT_PATHS;
#else
RT_PT_BIT PT_INITIAL_SAMPLES = 1u;
#endif

struct PtConstants {
  // The library's per-pass parameters. The name is NVIDIA's sample's: the library's neighbour choice reads
  // g_Const.restirPT.spatialResampling.numSpatialSamples (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/SpatialResampling.hlsli:50).
  RTXDI_PTParameters restirPT;
  RTXDI_RuntimeParameters runtime;  // the neighbour offsets' mask, the frame
  // The eyes of this trace, the last and the one before (xyz, metres).
  RT_PT_FLOAT4 eye;
  RT_PT_FLOAT4 previous_eye;
  RT_PT_FLOAT4 second_previous_eye;
  float minimum_throughput;  // an initial path whose throughput is shorter than this ends (0: none does)
  float roulette_continue;   // an initial path's chance to go on, from its second bounce (1: all go on)
  // Where a path's rays end, and past which a pixel takes no other's vertex but the sky's (metres). NVIDIA's rays have no end
  // (spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:170):
  // RTXDI_MAX_FLOAT32, unless the player's row shortens them.
  float reach;
  uint32_t flags;  // PT_*
  // How many bounces a perfect mirror's paths may have more: with the hits' materials every draw can be a mirror's, without them only the
  // first one, so one is used. src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/UserInterface.cpp:372, :390, :408.
  uint32_t extra_mirror_bounces;
  uint32_t torch_tries;  // of the one light a path's surface takes: how many torches it chooses among
};

#if defined(__cplusplus)
static_assert(offsetof(PtConstants, extra_mirror_bounces) == offsetof(PtConstants, flags) + sizeof(uint32_t)
                  && offsetof(PtConstants, torch_tries) == offsetof(PtConstants, extra_mirror_bounces) + sizeof(uint32_t)
                  && sizeof(PtConstants) == offsetof(PtConstants, torch_tries) + sizeof(uint32_t),
              "the shaders' block (rt_pt_common.hlsli g_Const) ends with the same words");
}  // namespace twattila::dlaa_helper
#endif

#undef RT_PT_BIT
#undef RT_PT_FLOAT
#undef RT_PT_FLOAT4

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PT_CONSTANTS_H_
