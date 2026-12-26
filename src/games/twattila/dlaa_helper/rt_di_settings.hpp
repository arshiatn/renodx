/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * RTXDI's parameter block is NVIDIA's (RTXDI-Library, NVIDIA RTX SDKs License).
 */

// NVIDIA's own settings block of the direct-light memory, filled whole in one place (R-2545, step A2 C2): from a named set, a
// history form (rt_di_presets.hpp) and the test switches. The passes read their settings from it alone.
// src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/DI/ReSTIRDIParameters.h:188 RTXDI_Parameters.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_SETTINGS_HPP_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_SETTINGS_HPP_

#include <cstdint>

#include <Rtxdi/DI/ReSTIRDIParameters.h>

#include "./rt_di_presets.hpp"

namespace twattila::dlaa_helper {

// b2's di_flags, the bits that go with the block (the shaders' names: rt_di_surface.hlsli).
inline constexpr uint32_t DI_BIAS_SHIFT = 1;        // test switch, two bits: 0 the set's, 1 surfaces alone, 2 pairwise, 3 none
inline constexpr uint32_t DI_NO_SPATIAL = 16;       // test switch: no neighbours
inline constexpr uint32_t DI_NO_BOIL = 128;         // test switch: no flicker filter
inline constexpr uint32_t DI_SUN = 256;             // the sun is one more light of the memory
inline constexpr uint32_t DI_SMOKE = 32768;         // the smoke's boxes are at the smoke's address: the torches' final rays meet them
inline constexpr uint32_t DI_LAST_SCENE = 512;      // DiHistoryForm::scene
inline constexpr uint32_t DI_HISTORY_REMIX = 1024;  // DiHistoryForm's two rules that NVIDIA's block has no field for
inline constexpr uint32_t DI_NO_TURNING = 2048;     // test switch: the second of them left out
inline constexpr uint32_t DI_NVIDIA_SHINE = 8192;   // real torches shine by NVIDIA's GGX

// What the block holds that belongs to the frame, not to a set.
struct DiFrame {
  RTXDI_ReservoirBufferParameters reservoirs;
  RTXDI_DIBufferIndices arrays;
  uint32_t permutation_random;
};

// The two rules come together or not at all: the shader has one bit for them.
static_assert(HISTORY_F20.depth_over_cosine == HISTORY_F20.drop_turned && HISTORY_F4.depth_over_cosine == HISTORY_F4.drop_turned
              && HISTORY_R.depth_over_cosine == HISTORY_R.drop_turned);

// NVIDIA's one switch for both ("Discard Invisible Samples", UI:928): rt_di_shade.hlsl reads the block's one field.
static_assert(TORCHES_ONLY.drop_blocked_light == TORCHES_ONLY.skip_fresh_history_ray
              && FULLSAMPLE_FAST.drop_blocked_light == FULLSAMPLE_FAST.skip_fresh_history_ray
              && FULLSAMPLE_MEDIUM.drop_blocked_light == FULLSAMPLE_MEDIUM.skip_fresh_history_ray
              && FULLSAMPLE_UNBIASED.drop_blocked_light == FULLSAMPLE_UNBIASED.skip_fresh_history_ray
              && FULLSAMPLE_ULTRA.drop_blocked_light == FULLSAMPLE_ULTRA.skip_fresh_history_ray);

[[nodiscard]] constexpr uint32_t DiHistoryFlags(const DiHistoryForm& form) {
  return ((form.scene == HistoryScene::LAST_FRAME) ? DI_LAST_SCENE : 0u) | (form.drop_turned ? DI_HISTORY_REMIX : 0u);
}

[[nodiscard]] inline RTXDI_Parameters MakeDiParameters(const DiPreset& preset, const DiHistoryForm& form, uint32_t test_flags, const DiFrame& frame) {
  uint32_t history_test = static_cast<uint32_t>(preset.history_test);
  uint32_t neighbour_test = static_cast<uint32_t>(preset.neighbour_test);
  switch ((test_flags >> DI_BIAS_SHIFT) & 3u) {
    case 1:  history_test = neighbour_test = RTXDI_BIAS_CORRECTION_BASIC; break;
    case 2:  history_test = neighbour_test = RTXDI_BIAS_CORRECTION_PAIRWISE; break;  // last frame's pixel: as 1
    case 3:  history_test = neighbour_test = RTXDI_BIAS_CORRECTION_OFF; break;
    default: break;
  }
  const bool spatial = (test_flags & DI_NO_SPATIAL) == 0u;
  const float flicker_filter = (((test_flags & DI_NO_BOIL) == 0u) ? preset.flicker_filter : 0.f);
  return {
      .reservoirBufferParams = frame.reservoirs,
      .bufferIndices = frame.arrays,
      .initialSamplingParams = {
          .numLocalLightSamples = preset.torch_tries,
          .numInfiniteLightSamples = preset.sun_tries,
          .numEnvironmentSamples = preset.sky_tries,
          .numBrdfSamples = preset.surface_ray_tries,
          .brdfCutoff = preset.surface_ray_cutoff,
          .brdfRayMinT = preset.surface_ray_min_distance,
          .localLightSamplingMode = static_cast<ReSTIRDI_LocalLightSamplingMode>(preset.torch_pick),
          .enableInitialVisibility = (preset.first_pick_ray ? 1u : 0u),
          .environmentMapImportanceSampling = (preset.sky_by_importance ? 1u : 0u),
      },
      .temporalResamplingParams = {
          .maxHistoryLength = form.frames,
          .biasCorrectionMode = static_cast<ReSTIRDI_TemporalBiasCorrectionMode>(history_test),
          .depthThreshold = form.depth_threshold,
          .normalThreshold = form.normal_threshold,
          .enableVisibilityShortcut = (preset.skip_fresh_history_ray ? 1u : 0u),
          .enablePermutationSampling = (preset.permutation ? 1u : 0u),
          .uniformRandomNumber = frame.permutation_random,
          .permutationSamplingThreshold = preset.permutation_roughness_threshold,
          .enableFallbackSampling = (preset.history_fallback ? 1u : 0u),
      },
      .boilingFilterParams = {
          .enableBoilingFilter = ((flicker_filter > 0.f) ? 1u : 0u),
          .boilingFilterStrength = flicker_filter,
      },
      .spatialResamplingParams = {
          .numSamples = (spatial ? preset.neighbours : 0u),
          .numDisocclusionBoostSamples = (spatial ? preset.boost_neighbours : 0u),
          .samplingRadius = preset.neighbour_radius,
          .biasCorrectionMode = static_cast<ReSTIRDI_SpatialBiasCorrectionMode>(neighbour_test),
          .depthThreshold = preset.neighbour_depth_threshold,
          .normalThreshold = preset.neighbour_normal_threshold,
          .targetHistoryLength = ((preset.boost_below_history == BOOST_BELOW_FORM) ? form.frames : preset.boost_below_history),
          .enableMaterialSimilarityTest = (preset.neighbour_material_test ? 1u : 0u),
          .discountNaiveSamples = (preset.leave_out_naive_samples ? 1u : 0u),
          .neighborOffsetSamplingMode = static_cast<ReSTIRDI_SpatialSamplingMode>(preset.neighbour_table),
      },
      .shadingParams = {
          .enableFinalVisibility = (preset.final_ray ? 1u : 0u),
          .reuseFinalVisibility = (preset.reuse_final_ray ? 1u : 0u),
          .finalVisibilityMaxAge = preset.final_ray_max_age,
          .finalVisibilityMaxDistance = preset.final_ray_max_distance,
      },
  };
}

}  // namespace twattila::dlaa_helper

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_SETTINGS_HPP_
