/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The numbers are those of NVIDIA's RTXDI SDK and RTXPT (NVIDIA RTX SDKs License); no code of them is copied.
 */

// The values of one direct-light memory for torches, sun and sky (R-2545, step A1): five sets NVIDIA ships, each whole, and
// the torches' own. Never mix two sets: which rays agree with which rule is what makes a set right (test/tw_rt_sun_light: the
// sun's half shadow with each set against the light known by formula). The last frame's part of a set gives way to one of
// three whole history forms (DiHistoryForm); rt_di_settings.hpp fills NVIDIA's block from both.
//
// Sources, by their short names below:
//   UI    RTXDI SDK fdbd9b3, Samples/FullSample/Source/UserInterface.cpp (ApplyPreset; its start is LIB's defaults, :138-142)
//   LIB   RTXDI-Library b67f61c, Source/ReSTIRDI.cpp:38-100 (what a preset leaves alone keeps this)
//   INTRO RTXPT 303b408, Rtxpt/IntroSample/IntroSample.cpp:801-848 (made once) with IntroSampleUI.h:39-55 on top every frame
//         (IntroSample.cpp:924-944, :965-969)
//   PIN   RTXDI-Library a14e079c, Source/ReSTIRDI.cpp:38-118: the library RTXPT 303b408 is built with (its External/Rtxdi), older
//         than LIB: no fallback for last frame's pixel and one neighbour table
//   RMX   RTX Remix dxvk-remix a437ee8, src/dxvk/rtx_render and src/dxvk/shaders/rtx/pass/rtxdi (the forms F4 and R)
// test/tw_rt_sun_light/presets_check.py reads the same files, compares every field and reports a field of the library's
// parameters (Rtxdi/DI/ReSTIRDIParameters.h) that DiPreset does not hold. Not values of a set, so not here:
// uniformRandomNumber (drawn anew each frame) and enableDenoiserInputPacking (which pass writes FullSample's denoiser inputs).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_PRESETS_HPP_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_PRESETS_HPP_

#include <cstdint>

namespace twattila::dlaa_helper {

// How the torch tries find their torches (RTXDI ReSTIRDI_LocalLightSamplingMode).
enum class TorchPick : uint32_t {
  EVEN = 0,   // every torch alike
  POWER = 1,  // by brightness, from tiles drawn so out of the whole list (rt_light_pdf.hlsl LIGHT_POWER_TILES)
  CELLS = 2,  // ReGIR: from a list the pixel's cell of the world drew by light
};

// What a reused light is weighed with (RTXDI RTXDI_BIAS_CORRECTION_*).
enum class ReuseTest : uint32_t {
  NONE = 0,     // nothing asked: darker still, and for a moment too bright where a surface was just uncovered [NV: RTXDI Doc/NoiseAndBias.md:53]
  SURFACE = 1,  // the light the other pixel would get, no ray: dark around shadows
  RAY = 3,      // the same with a ray from the other pixel
};

// Which table the neighbours' places come from (RTXDI ReSTIRDI_SpatialSamplingMode); it needs its own table filled.
enum class NeighbourTable : uint32_t {
  EVEN_SPREAD = 0,
  QUADRANTS = 1,  // an even count, two and two in opposite quadrants
};

// DiPreset::boost_below_history: as many frames as the history form keeps.
inline constexpr uint32_t BOOST_BELOW_FORM = UINT32_MAX;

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
  bool sky_by_importance;  // the sky try and the surface ray are balanced by the sky map's chances; false: the sky counts as even
  bool first_pick_ray;     // a blocked light is thrown out before any reuse

  // Last frame's pixel.
  uint32_t history_frames;
  ReuseTest history_test;
  float history_depth_threshold;
  float history_normal_threshold;
  bool skip_fresh_history_ray;  // only right together with drop_blocked_light
  bool permutation;
  // FullSample leaves the permutation out where the roughness it shades with, raised by the surface's curvature, times this is
  // above the material's own (RAB_LightSampling.hlsli:144-154). 0: nowhere left out.
  float permutation_roughness_threshold;
  bool history_fallback;  // no matching surface last frame: the pixel's own place without the depth and normal tests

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

  bool final_ray;
  bool reuse_final_ray;
  uint32_t final_ray_max_age;
  float final_ray_max_distance;
  // Only right if every ray sees the same things, every reused pixel is asked with a ray and no old answer is kept. Fast and Medium break it:
  // darker beside shadows and under leaves, which NVIDIA accepts (RTXDI Doc/NoiseAndBias.md:47, :59).
  bool drop_blocked_light;

  // How much each light changed goes to the denoiser (rt_di_gradient.hlsl; NVIDIA's NRD alone, Ray Reconstruction takes none
  // [NV: FullSample SceneRenderer.cpp:1530-1531]).
  bool change_for_denoiser;
};

// With the sun or the sky in the list: a ray at every reused pixel, the final ray always new.
inline constexpr DiPreset FULLSAMPLE_UNBIASED = {
    .torch_tries = 8,                              // UI:247, :250
    .torch_pick = TorchPick::EVEN,                 // UI:246; its number for the cells would be 16 (UI:249)
    .light_triangle_tries = 0,                     // FullSample has them among the torches
    .sun_tries = 1,                                // UI:252
    .sky_tries = 1,                                // LIB:47
    .surface_ray_tries = 1,                        // UI:251
    .surface_ray_cutoff = 0.0001f,                 // LIB:41
    .surface_ray_min_distance = 0.001f,            // LIB:42
    .sky_by_importance = true,                     // LIB:44; FullSample: while the frame has a sky (SceneRenderer.cpp:1484)
    .first_pick_ray = true,                        // LIB:43
    .history_frames = 20,                          // LIB:56
    .history_test = ReuseTest::RAY,                // UI:256
    .history_depth_threshold = 0.1f,               // LIB:58
    .history_normal_threshold = 0.5f,              // LIB:59
    .skip_fresh_history_ray = false,               // UI:253
    .permutation = true,                           // LIB:61
    .permutation_roughness_threshold = 0.f,        // LIB:55, never set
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
    .final_ray = true,                             // LIB:95
    .reuse_final_ray = false,                      // UI:260
    .final_ray_max_age = 4,                        // LIB:96, not read without the reuse
    .final_ray_max_distance = 16.f,                // LIB:97, as above
    .drop_blocked_light = false,                   // UI:253: FullSample's one switch for both ("Discard Invisible Samples", UI:928)
    .change_for_denoiser = true,                   // UI:265
};

// A request without the sun and the sky in its list (TorchPreset): FULLSAMPLE_UNBIASED without their tries, with the neighbours' boost
// of RTXPT and Medium's filter. From the cells its tries stay 8, Medium's (UI:221, :224-225).
inline constexpr DiPreset TORCHES_ONLY = {
    .torch_tries = 8,                              // UI:247, :250
    .torch_pick = TorchPick::EVEN,                 // UI:246; its number for the cells would be 16 (UI:249)
    .light_triangle_tries = 0,                     // FullSample has them among the torches
    .sun_tries = 0,                                // not in the list
    .sky_tries = 0,                                // not in the list
    .surface_ray_tries = 0,                        // without a sky it finds nothing
    .surface_ray_cutoff = 0.0001f,                 // LIB:41
    .surface_ray_min_distance = 0.001f,            // LIB:42
    .sky_by_importance = true,                     // LIB:44; FullSample: while the frame has a sky (SceneRenderer.cpp:1484)
    .first_pick_ray = true,                        // LIB:43
    .history_frames = 20,                          // LIB:56
    .history_test = ReuseTest::RAY,                // UI:256
    .history_depth_threshold = 0.1f,               // LIB:58
    .history_normal_threshold = 0.5f,              // LIB:59
    .skip_fresh_history_ray = false,               // UI:253
    .permutation = true,                           // LIB:61
    .permutation_roughness_threshold = 0.f,        // LIB:55, never set
    .history_fallback = true,                      // LIB:63
    .neighbours = 2,                               // UI:258, 1 before the rounding
    .boost_neighbours = 8,                         // UI:259
    .boost_below_history = BOOST_BELOW_FORM,       // RTXPT 303b408, Rtxpt/RTXDI/SpatialResampling.hlsl:49
    .neighbour_radius = 32.f,                      // LIB:83
    .neighbour_test = ReuseTest::RAY,              // UI:257
    .neighbour_depth_threshold = 0.1f,             // LIB:81
    .neighbour_normal_threshold = 0.5f,            // LIB:82
    .neighbour_material_test = true,               // LIB:84
    .leave_out_naive_samples = false,              // LIB:85
    .neighbour_table = NeighbourTable::QUADRANTS,  // LIB:87
    .flicker_filter = 0.2f,                        // FULLSAMPLE_MEDIUM's, UI:229-230
    .final_ray = true,                             // LIB:95
    .reuse_final_ray = false,                      // UI:260
    .final_ray_max_age = 4,                        // LIB:96, not read without the reuse
    .final_ray_max_distance = 16.f,                // LIB:97, as above
    .drop_blocked_light = false,                   // UI:253: FullSample's one switch for both ("Discard Invisible Samples", UI:928)
    .change_for_denoiser = true,                   // UI:265
};

// `preset` while the sky is no light of the memory: its try and the surface ray's, which only the sky pays for (step A4), are 0,
// so RTXDI's balance between a kind's own tries and the surface ray's counts none that does not run.
constexpr DiPreset WithoutSky(DiPreset preset) {
  preset.sky_tries = 0;
  preset.surface_ray_tries = 0;
  return preset;
}

// `preset` with the sky a light of the memory in a frame without its map: no try of it [NV: RTXDI FullSample LightingPasses.cpp:492-494].
// [OURS OP-291: the surface's ray alone brings it, right by itself; FullSample's is an infinite light then (PrepareLightsPass.cpp:442-456).]
constexpr DiPreset SurfaceRayAlone(DiPreset preset) {
  preset.sky_tries = 0;
  preset.sky_by_importance = false;
  return preset;
}

// FullSample's fastest preset: four tries, and no question to the other pixel, last frame's or a neighbour's, whether its light reaches it:
// the darkest beside shadows. Left out of it: half of the pixels a frame (UI:197), which NVIDIA's guide says to avoid with Ray Reconstruction
// [NV: DLSS-RR Integration Guide 3.5]. [OURS OP-686: with NRD too, where FullSample lights half (SceneRenderer.cpp:1499-1512); RTX Remix lights
// every pixel with NRD (rtx_sparse_rendering.cpp:324-328), and the torches share one denoiser with the paths, which has one such switch]
inline constexpr DiPreset FULLSAMPLE_FAST = {
    .torch_tries = 4,                // UI:201, :203
    .torch_pick = TorchPick::POWER,  // UI:199
    .light_triangle_tries = 0,
    .sun_tries = 1,                                // UI:205
    .sky_tries = 1,                                // LIB:47
    .surface_ray_tries = 0,                        // UI:204
    .surface_ray_cutoff = 0.0001f,                 // LIB:41
    .surface_ray_min_distance = 0.001f,            // LIB:42
    .sky_by_importance = true,                     // LIB:44; FullSample: while the frame has a sky (SceneRenderer.cpp:1484)
    .first_pick_ray = true,                        // LIB:43
    .history_frames = 20,                          // LIB:56
    .history_test = ReuseTest::NONE,               // UI:209
    .history_depth_threshold = 0.1f,               // LIB:58
    .history_normal_threshold = 0.5f,              // LIB:59
    .skip_fresh_history_ray = true,                // UI:206
    .permutation = true,                           // LIB:61
    .permutation_roughness_threshold = 0.f,        // LIB:55, never set
    .history_fallback = true,                      // LIB:63
    .neighbours = 2,                               // UI:211, 1 before the rounding
    .boost_neighbours = 2,                         // UI:212
    .boost_below_history = 0,                      // LIB:86
    .neighbour_radius = 32.f,                      // LIB:83
    .neighbour_test = ReuseTest::NONE,             // UI:210
    .neighbour_depth_threshold = 0.1f,             // LIB:81
    .neighbour_normal_threshold = 0.5f,            // LIB:82
    .neighbour_material_test = true,               // LIB:84
    .leave_out_naive_samples = false,              // LIB:85
    .neighbour_table = NeighbourTable::QUADRANTS,  // LIB:87
    .flicker_filter = 0.2f,                        // UI:207-208
    .final_ray = true,                             // LIB:95
    .reuse_final_ray = true,                       // UI:213
    .final_ray_max_age = 4,                        // LIB:96
    .final_ray_max_distance = 16.f,                // LIB:97
    .drop_blocked_light = true,                    // UI:206
    .change_for_denoiser = false,                  // UI:215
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
    .sky_by_importance = true,                     // LIB:44; FullSample: while the frame has a sky (SceneRenderer.cpp:1484)
    .first_pick_ray = true,                        // LIB:43
    .history_frames = 20,                          // LIB:56
    .history_test = ReuseTest::RAY,                // UI:231
    .history_depth_threshold = 0.1f,               // LIB:58
    .history_normal_threshold = 0.5f,              // LIB:59
    .skip_fresh_history_ray = true,                // UI:228
    .permutation = true,                           // LIB:61
    .permutation_roughness_threshold = 0.f,        // LIB:55, never set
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
    .final_ray = true,                             // LIB:95
    .reuse_final_ray = true,                       // UI:235
    .final_ray_max_age = 4,                        // LIB:96
    .final_ray_max_distance = 16.f,                // LIB:97
    .drop_blocked_light = true,                    // UI:228
    .change_for_denoiser = true,                   // UI:240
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
    .sky_by_importance = true,                     // LIB:44; FullSample: while the frame has a sky (SceneRenderer.cpp:1484)
    .first_pick_ray = true,                        // LIB:43
    .history_frames = 20,                          // LIB:56
    .history_test = ReuseTest::RAY,                // UI:282
    .history_depth_threshold = 0.1f,               // LIB:58
    .history_normal_threshold = 0.5f,              // LIB:59
    .skip_fresh_history_ray = false,               // UI:279
    .permutation = true,                           // LIB:61
    .permutation_roughness_threshold = 0.f,        // LIB:55, never set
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
    .final_ray = true,                             // LIB:95
    .reuse_final_ray = false,                      // UI:286
    .final_ray_max_age = 4,                        // LIB:96, not read without the reuse
    .final_ray_max_distance = 16.f,                // LIB:97, as above
    .drop_blocked_light = false,                   // UI:279
    .change_for_denoiser = true,                   // UI:291
};

// Torch Light Quality (dlaa_bridge.h RT_DI_TORCH_QUALITY_SHIFT), FullSample's presets by their names.
enum class TorchQuality : uint32_t {
  OWN = 0,  // TORCHES_ONLY
  // These two never with the sun in the memory: rt_di_shade.hlsl leaves the sun's final ray to StoreSun, so its pick would pass for an
  // asked one.
  FAST = 1,
  MEDIUM = 2,
  UNBIASED = 3,
  ULTRA = 4,
};

// The set of a request without the sun and the sky in its list; any other number is OWN. `from_cells`: no tile's list bounds the
// torches, and the cells hold them all. Unbiased still tries 8 evenly from the whole list, as FullSample does (UI:246-247).
constexpr DiPreset TorchPreset(TorchQuality quality, bool from_cells) {
  DiPreset preset = TORCHES_ONLY;
  if (quality == TorchQuality::FAST) {
    preset = WithoutSky(FULLSAMPLE_FAST);  // 4 tries either way (UI:200-201)
  } else if (quality == TorchQuality::MEDIUM) {
    preset = WithoutSky(FULLSAMPLE_MEDIUM);  // 8 tries either way (UI:223-225)
  } else if (quality == TorchQuality::UNBIASED) {
    preset = WithoutSky(FULLSAMPLE_UNBIASED);
  } else if (quality == TorchQuality::ULTRA) {
    preset = WithoutSky(FULLSAMPLE_ULTRA);  // 16 tries either way (UI:274-275)
  }
  preset.sun_tries = 0;
  if (!from_cells) {
    preset.torch_pick = TorchPick::EVEN;  // a tile's list has neither cells nor power tiles
  } else if (preset.torch_pick == TorchPick::EVEN && quality != TorchQuality::UNBIASED) {
    preset.torch_pick = TorchPick::CELLS;  // the torches' own set
  }
  return preset;
}

// The direct memory beside RTXPT's own bounce light (IntroSample's start step 8, IntroSampleUI.h:22). It needs ONE ray
// function for all its rays: only then may it throw a blocked light out.
inline constexpr DiPreset INTRO_STEP_8 = {
    .torch_tries = 8,                                // IntroSampleUI.h:43
    .torch_pick = TorchPick::EVEN,                   // INTRO:809
    .light_triangle_tries = 8,                       // IntroSampleUI.h:44
    .sun_tries = 1,                                  // IntroSampleUI.h:45
    .sky_tries = 0,                                  // IntroSampleUI.h:46
    .surface_ray_tries = 0,                          // INTRO:806
    .surface_ray_cutoff = 0.0001f,                   // PIN:41, not read without tries
    .surface_ray_min_distance = 0.001f,              // PIN:42, as above
    .sky_by_importance = false,                      // INTRO:808
    .first_pick_ray = true,                          // its own code, IntroReSTIRDI_Initial.hlsl:163-176 (the library's is off, INTRO:807)
    .history_frames = 20,                            // IntroSampleUI.h:41
    .history_test = ReuseTest::RAY,                  // IntroSampleUI.h:50
    .history_depth_threshold = 0.1f,                 // IntroSampleUI.h:52
    .history_normal_threshold = 0.5f,                // IntroSampleUI.h:53
    .skip_fresh_history_ray = false,                 // INTRO:823
    .permutation = true,                             // IntroSampleUI.h:51
    .permutation_roughness_threshold = 0.f,          // PIN:55, never set
    .history_fallback = false,                       // PIN has none
    .neighbours = 2,                                 // IntroSampleUI.h:48
    .boost_neighbours = 8,                           // INTRO:840
    .boost_below_history = 12,                       // INTRO:841
    .neighbour_radius = 32.f,                        // IntroSampleUI.h:42
    .neighbour_test = ReuseTest::RAY,                // INTRO:842
    .neighbour_depth_threshold = 0.1f,               // IntroSampleUI.h:52
    .neighbour_normal_threshold = 0.5f,              // IntroSampleUI.h:53
    .neighbour_material_test = false,                // INTRO:846
    .leave_out_naive_samples = false,                // IntroSampleUI.h:49
    .neighbour_table = NeighbourTable::EVEN_SPREAD,  // INTRO:882: PIN's only table
    .flicker_filter = 0.f,                           // IntroSampleUI.h:54
    .final_ray = true,                               // INTRO:813
    .reuse_final_ray = false,                        // its own code, IntroReSTIRDI_Final.hlsl:77 (never the library's reuse)
    .final_ray_max_age = 4,                          // PIN:114, not read without the reuse
    .final_ray_max_distance = 16.f,                  // PIN:115, as above
    .drop_blocked_light = true,                      // its own code, IntroReSTIRDI_Final.hlsl:96
    .change_for_denoiser = false,                    // it has no such pass
};

// The scene that the ray from last frame's pixel asks.
enum class HistoryScene : uint32_t {
  THIS_FRAME,
  LAST_FRAME,  // kept whole, with its own light places: only a frame that has it may run such a form
};

// How last frame's light is reused, whole: it takes the place of DiPreset's history_frames, history_depth_threshold and
// history_normal_threshold; the set keeps its own history_test. Never one field alone: how long a history may be depends on the scene
// its ray asks (20 frames asked in this frame's scene leave a trail behind a moving shadow).
struct DiHistoryForm {
  uint32_t frames;
  float normal_threshold;
  float depth_threshold;
  bool depth_over_cosine;  // the depth threshold is divided by the cosine between the view and the surface, 0.01 at least
  HistoryScene scene;
  // A surface that the last camera saw flatter loses its history by chance: one old pixel is stretched over several new ones.
  // Both angles take this frame's normal, so an object's own turning does not count.
  bool drop_turned;
};

// FullSample's settings (UI, LIB:56-59; its LightingPasses.h:81 for the scene), with the ray that its own temporal pass leaves
// out (its shader never allows a bias correction). A test arm: more of a moving shadow stays wrong than with F4.
inline constexpr DiHistoryForm HISTORY_F20 = {
    .frames = 20,
    .normal_threshold = 0.5f,
    .depth_threshold = 0.1f,
    .depth_over_cosine = false,
    .scene = HistoryScene::LAST_FRAME,
    .drop_turned = false,
};

// RTX Remix's with ReSTIR GI beside it, as here (RMX rtx_options.h:652-654). The default wherever the last scene is kept.
inline constexpr DiHistoryForm HISTORY_F4 = {
    .frames = 4,                // RMX rtx_rtxdi_rayquery.h:95
    .normal_threshold = 0.8f,   // RMX rtxdi_temporal_reuse.comp.slang:110
    .depth_threshold = 0.01f,   // RMX rtxdi_temporal_reuse.comp.slang:109
    .depth_over_cosine = true,  // as above
    .scene = HistoryScene::LAST_FRAME,
    .drop_turned = true,  // RMX rtx_rtxdi_rayquery.h:81
};

// RTX Remix's without a kept scene: every frame that has no whole last scene.
inline constexpr DiHistoryForm HISTORY_R = {
    .frames = 4,
    .normal_threshold = 0.8f,
    .depth_threshold = 0.01f,
    .depth_over_cosine = true,
    .scene = HistoryScene::THIS_FRAME,
    .drop_turned = true,
};

}  // namespace twattila::dlaa_helper

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_PRESETS_HPP_
