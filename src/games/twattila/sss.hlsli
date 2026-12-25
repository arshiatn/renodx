/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SSS_HLSLI_
#define SRC_GAMES_TWATTILA_SSS_HLSLI_

// Screen-space shadows (screen_space_shadows.hpp): the settings of its compute shaders (sss_depth, sss_setup, sss_bend,
// sss_blur, sss_debug).
#define WAVE_SIZE 64

cbuffer sss_settings : register(b2)
{
  float2 g_sss_size;          // the depth's size (the screen's)
  float2 g_sss_inverse_size;
  float g_sss_thickness;      // Bend's SurfaceThickness
  float g_sss_samples;        // samples per pixel (the shadow's length in pixels)
  float g_sss_contrast;       // Bend's ShadowContrast
  float g_sss_edge_threshold; // Bend's BilinearThreshold
  float g_sss_hard_samples;   // Bend's HARD_SHADOW_SAMPLES
  float g_sss_fade_samples;   // Bend's FADE_OUT_SAMPLES
  float g_sss_ignore_edges;   // Bend's IgnoreEdgePixels
  float g_sss_precision;      // Bend's UsePrecisionOffset
  float g_sss_along_ray;      // Bend's BilinearSamplingOffsetMode
  float g_sss_softness;       // sss_blur: its taps this many pixels apart, 0 off
  float g_sss_debug_view;     // sss_debug: 1 the occlusion, 2 with the screen edge's limit
  float g_sss_mirror_edges;   // Bend's MirrorEdges (RenoDX)
  float g_sss_sun_direction;  // sss_setup: sun_direction's first float in lighting_VS_PS (Attila c0.y: 1)
  float2 g_sss_render_size;   // the 3D image's (DLSS: the depth's top-left corner; else the depth's size)
  float g_sss_foliage_light;  // Light Through Foliage: the sun's share through what grass and leaves shadow (sss_depth, sss_bend)
  float g_sss_foliage_bit;    // where the G-buffer marks foliage (sss_depth t3's alpha byte; Warhammer III 128), 0: none
  float g_sss_debug_upscaled; // sss_debug: 1 drawn over the display-size picture, the upscaler before the tone mapper
}

// sss_bend_extended's, sss_soft's and sss_lights' (screen_space_shadows.hpp ExtendedSettings; unused by the others).
cbuffer sss_extended : register(b4)
{
  float g_sss_auto_thickness;  // Auto Thickness: 1 on
  float g_sss_sun_tangent;     // Softer Away from the Caster: tan of half the sun's disk, 0 off (u1 the penumbra)
  float g_sss_thin_light;      // Light Through Banners: their share of the sun (t2 their depth), 0 off
  float g_sss_coloured;        // Coloured Shadows: 1 (u2 the filter)
  float g_sss_albedo_power;    // the G-buffer colour's gamma (t3)
  float g_sss_soft_radius;     // the penumbra's most, render pixels
  uint g_sss_lights_wanted;    // torch and fire shadows: how many lights (sss_lights)
  uint g_sss_light_draws;      // the light draws' records last frame (sss_lights t1)
  float g_sss_light_range;     // torch and fire shadows: lights within this many units of the camera, 0 any (sss_lights)
  uint g_sss_light_cull;        // R-817 L1: 1 where the cull spheres may cut the march (sss_lights_reach), 0 every R_j +inf
  uint g_sss_light_reach_floor; // R-817 Q3 (a): 1 every R_j at least the largest reach seen this session (sss_lights_reach)
  float g_sss_units_per_metre;  // the lights' places' (sss_lights): 1, on a campaign map its scale
}

#endif  // SRC_GAMES_TWATTILA_SSS_HLSLI_
