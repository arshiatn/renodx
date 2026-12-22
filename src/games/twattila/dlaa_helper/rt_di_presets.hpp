/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The numbers are those of NVIDIA's RTXDI SDK and RTXPT (NVIDIA RTX SDKs License); no code of them is copied.
 */

// The values of one direct-light memory for torches, sun and sky (R-2545, step A1): four sets NVIDIA ships, each whole.
// FULLSAMPLE_UNBIASED is the one in use. Never mix two sets: which rays agree with which rule is what makes a set right
// (test/tw_rt_sun_light: the sun's half shadow with each set against the light known by formula).
//
// Sources, by their short names below:
//   UI    RTXDI SDK fdbd9b3, Samples/FullSample/Source/UserInterface.cpp (ApplyPreset; its start is LIB's defaults, :138-142)
//   LIB   RTXDI-Library b67f61c, Source/ReSTIRDI.cpp:38-100 (what a preset leaves alone keeps this)
//   INTRO RTXPT 303b408, Rtxpt/IntroSample/IntroSample.cpp:801-848 (made once) with IntroSampleUI.h:39-55 on top every frame
//         (IntroSample.cpp:924-944, :965-969)
// test/tw_rt_sun_light/presets_check.py reads the same files and compares every field.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_PRESETS_HPP_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_PRESETS_HPP_

#include <cstdint>

namespace twattila::dlaa_helper {

// How the torch tries find their torches (RTXDI ReSTIRDI_LocalLightSamplingMode).
enum class TorchPick : uint32_t {
  EVEN = 0,   // every torch alike
  CELLS = 2,  // ReGIR: from a list the pixel's cell of the world drew by light
};

// What a reused light is weighed with (RTXDI RTXDI_BIAS_CORRECTION_*).
enum class ReuseTest : uint32_t {
  SURFACE = 1,  // the light the other pixel would get, no ray: dark around shadows
  RAY = 3,      // the same with a ray from the other pixel
};

// Which table the neighbours' places come from (RTXDI ReSTIRDI_SpatialSamplingMode); it needs its own table filled.
enum class NeighbourTable : uint32_t {
  EVEN_SPREAD = 0,
  QUADRANTS = 1,  // an even count, two and two in opposite quadrants
};

struct DiPreset {
  // The first pick. The tries are for each kind; a kind that is not in the list yet passes 0 (the surface ray only pays
  // with the sky: a torch or the sun can not be hit by a ray here).
  uint32_t torch_tries;
  TorchPick torch_pick;
  uint32_t light_triangle_tries;
  uint32_t sun_tries;
  uint32_t sky_tries;
  uint32_t surface_ray_tries;
  float surface_ray_cutoff;
  float surface_ray_min_distance;
  bool first_pick_ray;  // a blocked light is thrown out before any reuse

  // Last frame's pixel.
  uint32_t history_frames;
  ReuseTest history_test;
  float history_depth_threshold;
  float history_normal_threshold;
  bool skip_fresh_history_ray;  // only right together with drop_blocked_light
  bool permutation;
  bool history_fallback;

  // This frame's neighbours. The counts are after FullSample's rounding to an even number (UI:66-71).
  uint32_t neighbours;
  uint32_t boost_neighbours;
  uint32_t boost_below_history;  // 0: the boost never runs
  float neighbour_radius;
  ReuseTest neighbour_test;
  float neighbour_depth_threshold;
  float neighbour_normal_threshold;
  bool neighbour_material_test;
  bool leave_out_naive_samples;
  NeighbourTable neighbour_table;

  float flicker_filter;  // 0: off

  // The final ray.
  bool reuse_final_ray;
  uint32_t final_ray_max_age;
  float final_ray_max_distance;
  bool drop_blocked_light;  // only right if every ray sees the same things (with leaves in the final ray alone: -76 %)
};

// The set in use: a ray at every reused pixel, the final ray always new.
inline constexpr DiPreset FULLSAMPLE_UNBIASED = {
    .torch_tries = 8,                              // UI:247, :250
    .torch_pick = TorchPick::EVEN,                 // UI:246; its number for the cells would be 16 (UI:249)
    .light_triangle_tries = 0,                     // FullSample has them among the torches
    .sun_tries = 1,                                // UI:252
    .sky_tries = 1,                                // LIB:47
    .surface_ray_tries = 1,                        // UI:251
    .surface_ray_cutoff = 0.0001f,                 // LIB:41
    .surface_ray_min_distance = 0.001f,            // LIB:42
    .first_pick_ray = true,                        // LIB:43
    .history_frames = 20,                          // LIB:56
    .history_test = ReuseTest::RAY,                // UI:256
    .history_depth_threshold = 0.1f,               // LIB:58
    .history_normal_threshold = 0.5f,              // LIB:59
    .skip_fresh_history_ray = false,               // UI:253
    .permutation = true,                           // LIB:61
    .history_fallback = true,                      // LIB:63
    .neighbours = 2,                               // UI:258, 1 before the rounding
    .boost_neighbours = 8,                         // UI:259
    .boost_below_history = 0,                      // LIB:86
    .neighbour_radius = 32.f,                      // LIB:83
    .neighbour_test = ReuseTest::RAY,              // UI:257
    .neighbour_depth_threshold = 0.1f,             // LIB:81
    .neighbour_normal_threshold = 0.5f,            // LIB:82
    .neighbour_material_test = true,               // LIB:84
    .leave_out_naive_samples = false,              // LIB:85
    .neighbour_table = NeighbourTable::QUADRANTS,  // LIB:87
    .flicker_filter = 0.f,                         // UI:254-255
    .reuse_final_ray = false,                      // UI:260
    .final_ray_max_age = 4,                        // LIB:96, not read without the reuse
    .final_ray_max_distance = 16.f,                // LIB:97, as above
    .drop_blocked_light = false,                   // UI:253: FullSample's one switch for both ("Discard Invisible Samples", UI:928)
};

// FullSample's start preset (UserInterface.h:214): no ray at the neighbours, the final ray kept for a few frames.
inline constexpr DiPreset FULLSAMPLE_MEDIUM = {
    .torch_tries = 8,                // UI:224-225
    .torch_pick = TorchPick::CELLS,  // UI:221
    .light_triangle_tries = 0,
    .sun_tries = 1,                                // UI:227
    .sky_tries = 1,                                // LIB:47
    .surface_ray_tries = 1,                        // UI:226
    .surface_ray_cutoff = 0.0001f,                 // LIB:41
    .surface_ray_min_distance = 0.001f,            // LIB:42
    .first_pick_ray = true,                        // LIB:43
    .history_frames = 20,                          // LIB:56
    .history_test = ReuseTest::RAY,                // UI:231
    .history_depth_threshold = 0.1f,               // LIB:58
    .history_normal_threshold = 0.5f,              // LIB:59
    .skip_fresh_history_ray = true,                // UI:228
    .permutation = true,                           // LIB:61
    .history_fallback = true,                      // LIB:63
    .neighbours = 2,                               // UI:233, 1 before the rounding
    .boost_neighbours = 8,                         // UI:234
    .boost_below_history = 0,                      // LIB:86
    .neighbour_radius = 32.f,                      // LIB:83
    .neighbour_test = ReuseTest::SURFACE,          // UI:232
    .neighbour_depth_threshold = 0.1f,             // LIB:81
    .neighbour_normal_threshold = 0.5f,            // LIB:82
    .neighbour_material_test = true,               // LIB:84
    .leave_out_naive_samples = false,              // LIB:85
    .neighbour_table = NeighbourTable::QUADRANTS,  // LIB:87
    .flicker_filter = 0.2f,                        // UI:229-230
    .reuse_final_ray = true,                       // UI:235
    .final_ray_max_age = 4,                        // LIB:96
    .final_ray_max_distance = 16.f,                // LIB:97
    .drop_blocked_light = true,                    // UI:228
};

inline constexpr DiPreset FULLSAMPLE_ULTRA = {
    .torch_tries = 16,               // UI:274-275
    .torch_pick = TorchPick::CELLS,  // UI:276
    .light_triangle_tries = 0,
    .sun_tries = 1,                                // UI:278
    .sky_tries = 1,                                // LIB:47
    .surface_ray_tries = 1,                        // UI:277
    .surface_ray_cutoff = 0.0001f,                 // LIB:41
    .surface_ray_min_distance = 0.001f,            // LIB:42
    .first_pick_ray = true,                        // LIB:43
    .history_frames = 20,                          // LIB:56
    .history_test = ReuseTest::RAY,                // UI:282
    .history_depth_threshold = 0.1f,               // LIB:58
    .history_normal_threshold = 0.5f,              // LIB:59
    .skip_fresh_history_ray = false,               // UI:279
    .permutation = true,                           // LIB:61
    .history_fallback = true,                      // LIB:63
    .neighbours = 4,                               // UI:284
    .boost_neighbours = 16,                        // UI:285
    .boost_below_history = 0,                      // LIB:86
    .neighbour_radius = 32.f,                      // LIB:83
    .neighbour_test = ReuseTest::RAY,              // UI:283
    .neighbour_depth_threshold = 0.1f,             // LIB:81
    .neighbour_normal_threshold = 0.5f,            // LIB:82
    .neighbour_material_test = true,               // LIB:84
    .leave_out_naive_samples = false,              // LIB:85
    .neighbour_table = NeighbourTable::QUADRANTS,  // LIB:87
    .flicker_filter = 0.f,                         // UI:280-281
    .reuse_final_ray = false,                      // UI:286
    .final_ray_max_age = 4,                        // LIB:96, not read without the reuse
    .final_ray_max_distance = 16.f,                // LIB:97, as above
    .drop_blocked_light = false,                   // UI:279
};

// The direct memory beside RTXPT's own bounce light (IntroSample's start step 8, IntroSampleUI.h:22). It needs ONE ray
// function for all its rays: only then may it throw a blocked light out.
inline constexpr DiPreset INTRO_STEP_8 = {
    .torch_tries = 8,                                // IntroSampleUI.h:43
    .torch_pick = TorchPick::EVEN,                   // INTRO:809
    .light_triangle_tries = 8,                       // IntroSampleUI.h:44
    .sun_tries = 1,                                  // IntroSampleUI.h:45
    .sky_tries = 0,                                  // IntroSampleUI.h:46
    .surface_ray_tries = 0,                          // INTRO:806
    .surface_ray_cutoff = 0.0001f,                   // LIB:41, not read without tries
    .surface_ray_min_distance = 0.001f,              // LIB:42, as above
    .first_pick_ray = true,                          // its own code, IntroReSTIRDI_Initial.hlsl:163-176 (the library's is off, INTRO:807)
    .history_frames = 20,                            // IntroSampleUI.h:41
    .history_test = ReuseTest::RAY,                  // IntroSampleUI.h:50
    .history_depth_threshold = 0.1f,                 // IntroSampleUI.h:52
    .history_normal_threshold = 0.5f,                // IntroSampleUI.h:53
    .skip_fresh_history_ray = false,                 // INTRO:823
    .permutation = true,                             // IntroSampleUI.h:51
    .history_fallback = true,                        // LIB:63
    .neighbours = 2,                                 // IntroSampleUI.h:48
    .boost_neighbours = 8,                           // INTRO:840
    .boost_below_history = 12,                       // INTRO:841
    .neighbour_radius = 32.f,                        // IntroSampleUI.h:42
    .neighbour_test = ReuseTest::RAY,                // INTRO:842
    .neighbour_depth_threshold = 0.1f,               // IntroSampleUI.h:52
    .neighbour_normal_threshold = 0.5f,              // IntroSampleUI.h:53
    .neighbour_material_test = false,                // INTRO:846
    .leave_out_naive_samples = false,                // IntroSampleUI.h:49
    .neighbour_table = NeighbourTable::EVEN_SPREAD,  // INTRO:882: the table without quadrants
    .flicker_filter = 0.f,                           // IntroSampleUI.h:54
    .reuse_final_ray = false,                        // its own code, IntroReSTIRDI_Final.hlsl:77 (never the library's reuse)
    .final_ray_max_age = 4,                          // LIB:96, not read without the reuse
    .final_ray_max_distance = 16.f,                  // LIB:97, as above
    .drop_blocked_light = true,                      // its own code, IntroReSTIRDI_Final.hlsl:96
};

}  // namespace twattila::dlaa_helper

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_PRESETS_HPP_
