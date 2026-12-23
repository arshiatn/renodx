/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SMOKE_MAP_HLSLI_
#define SRC_GAMES_TWATTILA_SMOKE_MAP_HLSLI_

// Smoke shadows without rays (smoke_map.hpp): NVIDIA's Particle Shadow Mapping (Bavoil and Jansen, GDC 2013) in the nested
// maps of NVIDIA's Donut (CascadedShadowMap.cpp SetupForPlanarViewStable; MIT). One texture array, two slices a texel (red
// the one nearer the sun): its first layer says which columns hold smoke, then each map's slices, the nearest map first. An
// array, not the slides' 3D texture: the same reads (they blend between slices by hand), and Direct3D 11 shares only 2D
// textures with the helper, whose fog reads it.
#include "./smoke_map_read.hlsli"
#define SMOKE_MAP_REACH 1024.f  // metres of view the last map covers; each one before it a quarter
#define SMOKE_CORE 0.75f         // of a puff's radius: no shade past it (smoke_map_splat)
#define SMOKE_MAP_TILE 8u       // texels of a map across one texel of the first layer, and smoke_map_carry's group

cbuffer smoke_map_settings : register(b2)
{
  float g_smoke_sun_direction;  // its first float in lighting_VS_PS; -1: the rays' sun texture has it (smoke_map_setup)
  float g_smoke_strength;
  uint g_smoke_map_size;        // texels across a map
  uint g_smoke_slices;          // of a map, even
  float2 g_smoke_render_size;   // the 3D image's (DLSS: the depth's top-left corner)
  uint g_smoke_particles;       // streamed out last frame
  float g_smoke_sea;            // 1: the campaign map, whose places below its sea (y = 0) are taken at the water (rt_positions)
  float3 g_smoke_eye;           // the helper's places are from here (rt_core.hpp Runtime::eye; 0: the map's origin)
  float g_smoke_least;          // the opacity over area under which a puff shows no shadow, in the game's units
}

struct SmokePuff
{
  float3 place;       // its centre along right, up and toward the sun
  float radius;
  float opacity;      // at its middle
  float3 padding;
};

#endif  // SRC_GAMES_TWATTILA_SMOKE_MAP_HLSLI_
