/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The host half of the unified mode's ReSTIR PT module (R-1865 step P-0), without a D3D12 call: NVIDIA's parameters by
// denoiser, reuse row and test arm, the constant block (b6) a frame, the passes the frame runs and the resources' sizes.
// rt_d3d12.hpp and test\tw_rt_pt include it; the program compiles RTXDI-Library 3.2's ReSTIRPT.cpp and RtxdiUtils.cpp
// from build\downloads (NVIDIA RTX SDKs License). This software contains source code provided by NVIDIA Corporation.
// The order of the settings is RTXDI FullSample's: the library's defaults for the denoiser, the Medium preset (its default),
// then the host's rules.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/UserInterface.cpp:340-357 and :384-401, :2274-2284;
// spec:rtxdi@fdbd9b3:Samples/FullSample/Source/App/SceneRenderer.cpp:985-1003.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#if defined(RENODX_PT_REUSE_TESTS)
#include <string_view>
#endif

#include <Rtxdi/PT/ReSTIRPT.h>

#include "./rt_pt_constants.h"

namespace twattila::dlaa_helper {

// A pixel traces one path a frame (PT_INITIAL_SAMPLES): the library's default (spec:rtxdi-lib@b67f61c:Source/ReSTIRPT.cpp:32) and all
// three presets' value (UserInterface.cpp:379, :397, :415), and what the host sends wherever ReSTIR runs.
// The reservoir stores its random index in 8 bits (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Reservoir.hlsli:276), so more
// paths would wrap it and break the replay.
static_assert(PT_INITIAL_SAMPLES == 1);

// The neighbour offsets' buffer (R8G8_SNORM; filled by rtxdi::FillNeighborOffsetBuffer), ReSTIR PT's own beside ReSTIR DI's.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/RtxdiResources.cpp:108-120.
inline constexpr uint32_t PT_NEIGHBOUR_OFFSETS = 8192;
static_assert(sizeof(RTXDI_PackedPTReservoir) == 64);

// RENODX_TW_DECORRELATE's test arms, each letter its value.
enum class PtArm : char {
  SHIPPED = 'f',          // the row's settings as they are
  NO_FIREFLY = 's',       // the firefly replacement off
  UNBIASED = '0',         // no decorrelation, no history cut by duplicates, the temporal pass's shadow check on
  UNIFORM = 'u',          // UNBIASED with a uniform chance of the initial sample
  HISTORY_CUT = 't',      // UNBIASED with the history cut by duplicates
  NO_SHADOW_CHECK = 'v',  // UNBIASED without the temporal pass's shadow check
  SPATIAL_ONLY = 'p',     // UNBIASED without the temporal pass
  INITIAL_ONLY = 'i',     // every pixel shows its preserved initial sample
  PERMUTATION = 'n',      // the temporal pass's permutation on
  SKY_UNCHECKED = 'k',    // PtFrame::sky_first without the temporal pass's shadow check
};

// NVIDIA's three presets, by the request's values (dlaa_bridge.h RT_RESTIR_UNIFIED_QUALITY_SHIFT).
enum class PtQuality : uint32_t { MEDIUM = 0, FAST = 1, ULTRA = 2 };

#if defined(RENODX_PT_REUSE_TESTS)
// The forms of path reuse that tests play against each other (RENODX_TW_TEST_PT_REUSE; R-2549, R-2560, R-2562): RTXDI's own
// neighbours by their number, no reuse as NVIDIA's RTXPT under Ray Reconstruction, and the 2026 paper's neighbours in pairs
// (rt_pt_pair.hlsli) with Falcor's released pictures (pair3) or the reach the paper's text asks for (pair3r); c: the pixel shows
// the light of all the paths it weighed. "": the shipped passes as they are. No pairs with the shine (PT_LOBES): their passes never
// write a moved path's hit distance, and `colour` puts the shine into the matte light as well.
struct PtReuse {
  std::string_view word;
  uint32_t neighbours = 0;  // RTXDI's spatial samples (0: the preset's)
  bool matched = false;
  bool none = false;
  uint32_t partners = 0;  // 0: RTXDI's spatial pass runs
  bool near_pictures = false;
  bool colour = false;
};
inline constexpr std::array<PtReuse, 13> PT_REUSES = {{
    {.word = ""},
    {.word = "near1", .neighbours = 1},
    {.word = "near2", .neighbours = 2},
    {.word = "near3", .neighbours = 3},
    {.word = "near4", .neighbours = 4},
    {.word = "near6", .neighbours = 6},
    {.word = "near8", .neighbours = 8},
    {.word = "match1", .neighbours = 1, .matched = true},
    {.word = "none", .none = true},
    {.word = "pair3", .neighbours = 1, .partners = 3},
    {.word = "pair3r", .neighbours = 1, .partners = 3, .near_pictures = true},
    {.word = "pair3c", .neighbours = 1, .partners = 3, .colour = true},
    {.word = "pair3rc", .neighbours = 1, .partners = 3, .near_pictures = true, .colour = true},
}};
inline constexpr uint32_t PT_PAIR_SLOT_BYTES = 20;  // rt_pt_pair.hlsli PtPairSlot
#endif

struct PtFrame {
  uint32_t width = 0;  // render pixels
  uint32_t height = 0;
  uint32_t index = 0;
  uint32_t bounces = 1;        // the bounces past the first hit (PathConstants::bounces), 0 to 8
  bool reconstructed = false;  // Ray Reconstruction denoises the frame
  // The Fast preset's passes, half the spatial radius, the Ultra preset's neighbour choice, the temporal pass's shadow check
  // before it combines: SetPtQuality's, or a test's arms.
  bool lean = false;
  bool near_reach = false;
  bool matched = false;
  bool balanced_raytraced = false;
  float reach = RTXDI_MAX_FLOAT32;  // PtConstants::reach
  bool history = false;             // PT_HISTORY
  bool game_motion = false;         // PT_GAME_MOTION
  bool game_depth = false;          // PT_GAME_DEPTH
  bool sky_first = false;           // PT_SKY_FIRST; before SetPtQuality, whose cut asks it
  bool sky_direct = false;          // PT_SKY_DIRECT
  bool sky_picked = false;          // this frame has the sky's map: every path's surface picks the sky too; before SetPtQuality as well
  bool no_caustics = false;         // PT_NO_CAUSTICS
  bool water_bent = false;          // PT_WATER_BENT
  bool lobes = false;               // PT_LOBES
  bool shine_whole = false;         // PT_SHINE_WHOLE
  bool sky_unread = false;          // PT_SKY_UNREAD
  bool psr = false;                 // PT_PSR and PT_PSR_RESAMPLED: what the mirrors show has its planes
  uint32_t mirror_bounces = 4;      // PtConstants::extra_mirror_bounces
  uint32_t smoothed_set = 0;        // this frame's of the two smoothed duplication maps
  std::array<float, 4> eye = {};    // PtConstants' three
  std::array<float, 4> previous_eye = {};
  std::array<float, 4> second_previous_eye = {};
  uint32_t bodies = 0;  // the temporal pass's -D PT_BODY_POINTS
  // Tests: the arm, its chance of the initial sample, and the path tracer's two cuts.
  PtArm arm = PtArm::SHIPPED;
  float decorrelation_factor = 0.4f;
  // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/UserInterface.cpp:386-388 (Medium).
  float minimum_throughput = 0.05f;
  float roulette_continue = 0.8f;
  uint32_t disocclusion_samples = 4;
  uint32_t torch_tries = 4;  // PtConstants::torch_tries [NV: the same file, :394]
  // The temporal pass's fallback, last frame's path of the same pixel. 1: where no last place fits. 0: none. 2 (tests): everywhere.
  uint32_t temporal_fallback = 1;
#if defined(RENODX_PT_REUSE_TESTS)
  PtReuse reuse = PT_REUSES[0];
#endif
};

// The path lengths' room in a reservoir (rt_pt_reservoir.hlsli Data2.w, -D PT_BODY_POINTS=3): 4 bits. SetPtQuality's most bounces, 8, and
// MakePtConstants' maxRcVertexLength, and a mirror's one bounce more (RAB_PathTrace; these builds never read the hits' materials, whose
// mirrors may take the whole budget).
static_assert(8 + 3 + 1 + 1 < 16);

// A light point's number in a reservoir (rt_pt_reservoir.hlsli Data0.y, -D PT_BODY_POINTS=3): 4 bits. The tries', then 13 newcomers, 14 the
// sun, 15 the sky.
inline constexpr uint32_t PT_MOST_TORCH_TRIES = 6;
static_assert(PT_MOST_TORCH_TRIES <= 13);

// The preset's values for the player's Bounces (1 to 3: NVIDIA's own depth, and one or two more).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/UserInterface.cpp:366-383 (Fast), :384-401 (Medium), :402-426 (Ultra); its
// maxBounceDepth 3, 3 and 4 are Bounces 1 here.
inline void SetPtQuality(PtQuality quality, uint32_t bounces, PtFrame* frame) {
  frame->bounces = std::clamp(bounces, 1u, 8u) - 1u;
  frame->lean = false;
  frame->matched = false;
  frame->minimum_throughput = 0.05f;
  frame->roulette_continue = 0.8f;
  frame->disocclusion_samples = 4;
  frame->torch_tries = 4;
  frame->mirror_bounces = 4;
  if (quality == PtQuality::FAST) {
    frame->lean = true;
    frame->minimum_throughput = 0.1f;
    frame->disocclusion_samples = 2;
    frame->torch_tries = 2;
    frame->mirror_bounces = 1;
  } else if (quality == PtQuality::ULTRA) {
    ++frame->bounces;
    frame->matched = true;
    frame->minimum_throughput = 0.02f;
    frame->roulette_continue = 1.f;
    frame->disocclusion_samples = 8;
    frame->torch_tries = PT_MOST_TORCH_TRIES;
    frame->mirror_bounces = 16;
  }
  // src: RTX Remix a437ee8 rtx_options.cpp:434, :492, :514.
  frame->water_bent = quality == PtQuality::ULTRA;
  // Both forms are NVIDIA's (dlaa_bridge.h RT_RESTIR_PT_FALLBACK). Off, a new place takes none of the wrong old place's light, too dark on open
  // ground; Fast has no pass in space, so there it would show one new path alone.
  frame->temporal_fallback = (quality == PtQuality::FAST) ? 1u : 0u;
  // The presets' numbers are for paths whose surfaces take the sky as a light sample (sky_picked): there a cut surface keeps its pick's part
  // of the sky and loses its own leaving ray's, as in NVIDIA's sample. With her numbers the cut takes more here than there while a path's
  // surfaces are matte (OP-005): all walls at 0.05 2.5 to 4.5 % against 1.1 to 2.7 %, calculated; gone with the hits' shine (R-2386 S6).
  // Without the sky's map the second surface's sky comes with the second ray alone, whoever brings the first surface's (its first ray,
  // or the game's own ambient in the hybrid), and the first surface's colour is in the throughput, as in NVIDIA's: at 0.05 the sky on the
  // ground beside a wall is lost wherever the two colours' product is under 0.029, most of Attila's walls. So RTXDI's own default then,
  // 0.01, in every preset, which NVIDIA's path tracer whose rays bring the sky has too.
  // With the map one sky is still a ray's alone: the first surface's, while its first ray brings it (sky_first). The throughput is that
  // surface's base colour there, at least 0.04 a channel (PtBaseColour), 0.069 in all: 0.05 and 0.02 never cut it, Fast's 0.1 would on every
  // surface darker than 0.058. So Fast has 0.05 there, and its own number where something else brings that sky, as NVIDIA's ReSTIR DI does.
  // (RTXPT has no such cut, only the weighted roulette.)
  // [OURS OP-324: her library's default where a frame has no map of the sky; measured, dark walls by day -1.6 % instead of -7.6 % at 0.05.
  // And Fast's 0.05 until the first surface's sky is not the first ray's any more.]
  // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/UserInterface.cpp:368, :386, :404 (the presets), Source/RenderPasses/LightingPasses/
  // LightingPasses.cpp:99 (the default), :103 (the sky's light sample), Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/
  // RAB_PathTracer.hlsli:101-109, :425-440, :469-472; NVIDIA-RTX RTXCR@9db7dd3:samples/pathtracer/shaders/PathtracingPass.rgs.hlsl:397-401,
  // src/Ui/PathtracerUi.h:106; RTXPT@303b408:Rtxpt/Shaders/PathTracer/PathTracer.hlsli:184-210.
  if (!frame->sky_picked) {
    frame->minimum_throughput = 0.01f;
  } else if (frame->sky_first) {
    frame->minimum_throughput = std::min(frame->minimum_throughput, 0.05f);
  }
}

inline PtConstants MakePtConstants(const PtFrame& frame) {
#if defined(CONTROL_PT_PARAMS_NONRR)
  constexpr bool reconstructed = false;
#else
  const bool reconstructed = frame.reconstructed;
#endif
  RTXDI_PTInitialSamplingParameters initial = rtxdi::GetDefaultReSTIRPTInitialSamplingParams();
  RTXDI_PTDecorrelationParameters decorrelation = rtxdi::GetDefaultReSTIRPTDecorrelationParams(reconstructed);
  RTXDI_PTTemporalResamplingParameters temporal = rtxdi::GetDefaultReSTIRPTTemporalResamplingParams(reconstructed);
  RTXDI_PTSpatialResamplingParameters spatial = rtxdi::GetDefaultReSTIRPTSpatialResamplingParams(reconstructed);
  RTXDI_PTHybridShiftPerFrameParameters shift = rtxdi::GetDefaultReSTIRPTHybridShiftParams();

  // RTXDI counts the primary surface as vertex 1 and a light sample as a vertex: b bounces past the first hit are
  // maxBounceDepth b + 3 (rt_rtxdi_pt_bridge.hlsli PT_MAX_BOUNCE_DEPTH).
  initial.numInitialSamples = PT_INITIAL_SAMPLES;
  initial.maxBounceDepth = frame.bounces + 3;
  initial.maxRcVertexLength = initial.maxBounceDepth + 1;
  shift.maxBounceDepth = initial.maxBounceDepth;
  shift.maxRcVertexLength = initial.maxRcVertexLength;

  auto mode = rtxdi::ReSTIRPT_ResamplingMode::TemporalAndSpatial;
  spatial.numSpatialSamples = 1;
  spatial.numDisocclusionBoostSamples = frame.disocclusion_samples;
  spatial.samplingRadius = 32.f;
  // Lean is the Fast preset's passes (UserInterface.cpp:366-383).
  if (frame.lean) {
    mode = rtxdi::ReSTIRPT_ResamplingMode::Temporal;
    spatial.numDisocclusionBoostSamples = 2;
  } else {
    if (frame.near_reach) {
      spatial.samplingRadius = 16.f;
    }
    spatial.enableSpatialHeuristicMode = (frame.matched ? 1 : 0);
  }
  // With the first surface's sky in the reservoirs, the shine's alone too, its shade is asked every frame, as in each NVIDIA form
  // that shows it: Falcor's shift, its temporal pass's too (spec:falcor@759aad0:Source/Modules/ReSTIRPathTracing/Shift.slang:384-391), or the last ray
  // of the direct light (spec:rtxdi-lib@b67f61c:Source/ReSTIRDI.cpp:95).
  temporal.enableVisibilityBeforeCombine = ((frame.balanced_raytraced || frame.sky_first || frame.lobes) ? 1 : 0);
  if (frame.temporal_fallback == 0) {
    temporal.enableFallbackSampling = 0;
  } else if (frame.temporal_fallback == 2) {
    // No two normals agree this well, so every place misses its own last one; the fallback asks no normal
    // (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/TemporalResampling.hlsli:102).
    temporal.normalThreshold = 2.f;
  }

  decorrelation.decorrelationFactor = frame.decorrelation_factor;
  switch (frame.arm) {
    case PtArm::SHIPPED: break;
    case PtArm::NO_FIREFLY:
      decorrelation.fireflyReplacementFilterEnable = 0;
      break;
    case PtArm::UNBIASED:
    case PtArm::UNIFORM:
    case PtArm::HISTORY_CUT:
    case PtArm::NO_SHADOW_CHECK:
    case PtArm::SPATIAL_ONLY:
      decorrelation.decorrelationMode =
          (frame.arm == PtArm::UNIFORM ? RTXDI_PTDecorrelationMode::Uniform : RTXDI_PTDecorrelationMode::None);
      decorrelation.fireflyReplacementFilterEnable = 0;
      decorrelation.fireflyReplacementBiasReduction = (frame.arm == PtArm::UNIFORM ? 0 : 1);
      temporal.duplicationBasedHistoryReduction = (frame.arm == PtArm::HISTORY_CUT ? 1 : 0);
      spatial.duplicationBasedHistoryReduction = temporal.duplicationBasedHistoryReduction;
      temporal.enableVisibilityBeforeCombine = (frame.arm == PtArm::NO_SHADOW_CHECK ? 0 : 1);
      if (frame.arm == PtArm::SPATIAL_ONLY) {
        mode = rtxdi::ReSTIRPT_ResamplingMode::Spatial;
      }
      break;
    case PtArm::INITIAL_ONLY:
      decorrelation.decorrelationMode = RTXDI_PTDecorrelationMode::Uniform;
      decorrelation.decorrelationFactor = 1.f;
      decorrelation.fireflyReplacementFilterEnable = 0;
      decorrelation.fireflyReplacementBiasReduction = 0;
      break;
    case PtArm::PERMUTATION:
      temporal.enablePermutationSampling = 1;
      break;
    case PtArm::SKY_UNCHECKED:
      temporal.enableVisibilityBeforeCombine = 0;
      break;
  }

#if defined(RENODX_PT_REUSE_TESTS)
  if (frame.reuse.none) {
    // src: spec:rtxpt@303b408:Rtxpt/SampleUI.h:162-165 (both ReSTIRs off under Ray Reconstruction).
    mode = rtxdi::ReSTIRPT_ResamplingMode::None;
    decorrelation.decorrelationMode = RTXDI_PTDecorrelationMode::None;
    decorrelation.fireflyReplacementFilterEnable = 0;
    temporal.duplicationBasedHistoryReduction = 0;
    spatial.duplicationBasedHistoryReduction = 0;
  } else if (frame.reuse.neighbours != 0) {
    // The library takes the larger of this count and the uncovered places'.
    spatial.numSpatialSamples = frame.reuse.neighbours;
    spatial.enableSpatialHeuristicMode = (frame.reuse.matched ? 1 : 0);
    // Pairs: the mode stays, for it gives the spatial pass a slot to read and another to write; the host runs the pairs' two passes
    // there. Their weights ask both ways, so the way back over time asks its shade too.
    if (frame.reuse.partners != 0 && frame.arm != PtArm::NO_SHADOW_CHECK) {
      temporal.enableVisibilityBeforeCombine = 1;
    }
  }
#endif
  // The factor alone decides whether the initial pass keeps a second copy of its samples, which nothing reads in this mode
  // (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Decorrelation.hlsli:47-50, :88-96).
  if (decorrelation.decorrelationMode == RTXDI_PTDecorrelationMode::None) {
    decorrelation.decorrelationFactor = 0.f;
  }
  // Falcor's option for moving scenes: a kept path's stored target is its way back's, so it holds the shadow test of its joint in every
  // frame (Falcor@759aad0:Source/Modules/ReSTIRPathTracing/Shift.slang:384-391), also in one that has no last scene.
  if (frame.bodies == 3) {
    temporal.enableVisibilityBeforeCombine = 1;
  }
  // The library joins at surfaces rougher than this.
  RTXDI_PTReconnectionParameters reconnection = rtxdi::GetDefaultReSTIRPTReconnectionParameters();
  if (frame.no_caustics) {
    reconnection.roughnessThreshold = std::max(reconnection.roughnessThreshold, PT_CAUSTIC_ROUGHNESS);
  }

  // The reservoir's one age field is the duplication map's stagnancy too, so its age limit is off whenever the map runs.
  // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/App/SceneRenderer.cpp:992-997.
  if (rtxdi::NeedsDuplicationMap(temporal, decorrelation)) {
    temporal.enableAgeBasedRejection = 0;
  }

  rtxdi::ReSTIRPTContext context({.RenderWidth = frame.width, .RenderHeight = frame.height});
  context.SetFrameIndex(frame.index);
  context.SetResamplingMode(mode);
  context.SetTemporalResamplingParameters(temporal);
  const RTXDI_ReservoirBufferParameters reservoirs = context.GetReservoirBufferParameters();
  return {
      .restirPT =
          {
              // Its two pads stay unset in the library (spec:rtxdi-lib@b67f61c:Source/RtxdiUtils.cpp:134), so only its values.
              .reservoirBuffer = {.reservoirBlockRowPitch = reservoirs.reservoirBlockRowPitch,
                                  .reservoirArrayPitch = reservoirs.reservoirArrayPitch},
              .bufferIndices = context.GetBufferIndices(),
              .initialSampling = initial,
              .decorrelation = decorrelation,
              .reconnection = reconnection,
              .temporalResampling = context.GetTemporalResamplingParameters(),
              .hybridShift = shift,
              .boilingFilter = rtxdi::GetDefaultReSTIRPTBoilingFilterParams(reconstructed),
              .spatialResampling = spatial,
          },
      .runtime = {.neighborOffsetMask = PT_NEIGHBOUR_OFFSETS - 1, .frameIndex = frame.index},
      .eye = frame.eye,
      .previous_eye = frame.previous_eye,
      .second_previous_eye = frame.second_previous_eye,
      .minimum_throughput = frame.minimum_throughput,
      .roulette_continue = frame.roulette_continue,
      .reach = frame.reach,
      .flags = (frame.history ? PT_HISTORY : 0u) | (frame.smoothed_set != 0 ? PT_SMOOTHED_SET : 0u) | (frame.game_motion ? PT_GAME_MOTION : 0u)
               | (frame.game_depth ? PT_GAME_DEPTH : 0u)
               | (frame.sky_first ? PT_SKY_FIRST : 0u) | (frame.sky_direct ? PT_SKY_DIRECT : 0u) | (frame.lobes ? PT_LOBES : 0u) | (frame.shine_whole ? PT_SHINE_WHOLE : 0u)
               | (frame.sky_unread ? PT_SKY_UNREAD : 0u) | (frame.no_caustics ? PT_NO_CAUSTICS : 0u) | (frame.water_bent ? PT_WATER_BENT : 0u) | (frame.psr ? PT_PSR | PT_PSR_RESAMPLED : 0u),
      .extra_mirror_bounces = frame.mirror_bounces,
      .torch_tries = frame.torch_tries,
  };
}

// The frame's `constants` as the water's pass takes them (rt_pt_water.hlsl): it reads no kept path, and where its mirrored ray meets
// nothing it brings the sky, also beside grass, whose blades that ray does not meet: asked, they would leave the water black there.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/GlassPass.hlsl:147-157.
inline PtConstants PtWaterConstants(PtConstants constants) {
  constants.flags &= ~(PT_HISTORY | PT_SKY_FIRST | PT_SKY_DIRECT);
  constants.flags |= PT_SKY_UNREAD;  // nobody reads own_sky from it
  return constants;
}

// The passes of a frame between its initial sampling and its final shading, which every module frame runs, in their order.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/RenderPasses/LightingPasses/ReSTIRPTRenderPasses.cpp:84-144.
struct PtPasses {
  bool select = false;
  bool temporal = false;
  bool boiling_filter = false;  // behind the temporal pass (rt_pt_group_tests.hlsl)
  bool spatial = false;
  bool firefly_test = false;  // behind the spatial pass (the same)
  bool duplication_map = false;
  bool smoothed_map = false;
  bool preserved = false;  // the initial sampling keeps its samples for the final shading
};

inline PtPasses PtPassesOf(const RTXDI_PTParameters& parameters) {
  const RTXDI_PTBufferIndices& slots = parameters.bufferIndices;
  const RTXDI_PTDecorrelationParameters& decorrelation = parameters.decorrelation;
  // The library's own test of a pass that runs (spec:rtxdi-lib@b67f61c:Source/ReSTIRPT.cpp:255: its slots differ).
  const bool temporal = slots.temporalResamplingInputBufferIndex != slots.temporalResamplingOutputBufferIndex;
  const bool spatial = slots.spatialResamplingInputBufferIndex != slots.spatialResamplingOutputBufferIndex;
  return {
      .select = spatial && parameters.spatialResampling.enableSpatialHeuristicMode != 0,
      .temporal = temporal,
      .boiling_filter = temporal && parameters.boilingFilter.enableBoilingFilter != 0,
      .spatial = spatial,
      // spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Decorrelation.hlsli:60-66.
      .firefly_test = spatial && temporal && decorrelation.fireflyReplacementFilterEnable != 0 && decorrelation.decorrelationMode != RTXDI_PTDecorrelationMode::None
                      && decorrelation.decorrelationFactor > 0.f,
      .duplication_map = temporal && rtxdi::NeedsDuplicationMap(parameters.temporalResampling, decorrelation),
      .smoothed_map = temporal && decorrelation.decorrelationMode == RTXDI_PTDecorrelationMode::Stagnancy
                      && decorrelation.decorrelationFactor > 0.f,
      // spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Decorrelation.hlsli:47-50.
      .preserved = decorrelation.decorrelationFactor > 0.f,
  };
}

// The module's buffers at a render size: NVIDIA's reservoirs of one slice (three slices of 64 bytes: a slot for each
// reuse pass's output and, last, the preserved initial samples: two where no pass keeps them) and its neighbour choice's four words a
// reservoir.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/RtxdiResources.cpp:175-187.
struct PtSizes {
  uint32_t slice_reservoirs = 0;
  uint64_t reservoir_bytes = 0;
  uint64_t selection_bytes = 0;
};

inline PtSizes PtSizesOf(uint32_t width, uint32_t height, bool preserved = true) {
  const uint32_t slice = rtxdi::CalculateReservoirBufferParameters(width, height, rtxdi::CheckerboardMode::Off).reservoirArrayPitch;
  return {
      .slice_reservoirs = slice,
      .reservoir_bytes = uint64_t{slice} * (rtxdi::c_NumReSTIRPTReservoirBuffers - (preserved ? 0 : 1)) * sizeof(RTXDI_PackedPTReservoir),
      .selection_bytes = uint64_t{slice} * 4 * sizeof(uint32_t),
  };
}

}  // namespace twattila::dlaa_helper
