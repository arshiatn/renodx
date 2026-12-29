/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Water Caustics: the sun's light bent by the waves onto the bed. NVIDIA's photon footprints [NV: Ray Tracing Gems II (2021), chapter
// 30: 30.3 steps 1 to 4, 30.3.1 neighbouring points' differences, 30.2.2 a quadrilateral on the two differences, added up; 30.3.3 her
// cascades], landed at eight fixed depths instead of by rays [REF: Iwasaki, Dobashi, Nishita, "A Fast Rendering Method for Refractive
// and Reflective Caustics Due to Water Surfaces", 2003: slicing planes; the water is level, so the light over level water's at a bed point
// depends on its place and depth alone].
// A slice holds the light at its depth, each point carried back to the surface along level water's own ray: still water gives its grid
// back at every depth. "Level water" is the way of the waves' mean normal in the level (it moves nothing) and the light the waves bring on
// the mean (LightBrought: one number for all levels, or the bed's brightness would jump where a level goes over to the next).
#ifndef SRC_GAMES_TWATTILA_WATER_LIGHT_HLSLI_
#define SRC_GAMES_TWATTILA_WATER_LIGHT_HLSLI_

static const uint WATER_LIGHT_LEVELS = 4u;     // 15 m (river strips alone), 30, 60, 120 m: the finest first; those not drawn: w 0
static const uint WATER_LIGHT_POINTS = 512u;   // a side of a level's wave map
static const uint WATER_LIGHT_LAST_MIP = 9u;   // of the wave map
static const uint WATER_LIGHT_TEXELS = 1024u;  // a side of a slice
static const uint WATER_LIGHT_SLICES = 8u;
static const uint WATER_LIGHT_TILE = 16u;      // texels a side of a slice's tile, read this frame or not (water_light_marks.cs)
static const uint WATER_LIGHT_TILES = WATER_LIGHT_TEXELS / WATER_LIGHT_TILE;
static const float WATER_LIGHT_HEIGHTS = 2000.f;  // metres the wave map's depth spans
static const float WATER_LIGHT_ETA = 1.f / 1.333f;

cbuffer WaterLight : register(b0) {
  float4 clip_to_eye[4];      // rows: a clip position (as the frame was drawn) to its place from the eye
  float4 levels[WATER_LIGHT_LEVELS];  // xy: the lowest x and z of the level's square, metres from the eye; z: its side; w: 1 drawn, else 0
  float4 water_depths[2];     // the slices, metres: 0.25 0.5 1 1.5 / 2 3 4 6
  float2 view_texels;         // the view's size in the depth picture
  float2 inverse_bed_size;    // 1 / the bed picture's size
  float3 eye;                 // world, for the game's shadow map
  float height_base;          // the wave map's depth 0.5, metres over the eye (the eye it was drawn from less this frame's)
  float strength;             // the row
  uint light_level;           // the level the bend and the footprints are made for
  uint light_slice;           // WATER_LIGHT_ONE_SLICE: the slice
  uint sun_visibility;        // bits: 1 the picture at t5 (the rays' occlusion, or the sun draw's mask), 2 the game's sun map
};

// The game's lighting_VS_PS as the water draw has it: sun_direction c0.yzw (the way the light goes), sun_colour c1, ambient cube c2 to c7,
// g_hdr_on c11.x.
cbuffer lighting_VS_PS : register(b1) {
  float4 lighting[12];
};

float WaterDepthOf(uint slice) {
  return water_depths[slice >> 2u][slice & 3u];
}

// xy: how far a metre of depth moves the light to the side; z: the light a horizontal metre lets in (the wave's cosine over its flat
// area x (1 - Fresnel)).
float3 LightThrough(float3 normal) {
  const float3 to_sun = -lighting[0].yzw;
  const float cosine = max(dot(to_sun, normal), 0.f);  // a wave's back face at a low sun
  const float inside = sqrt(1.f - (1.f - cosine * cosine) * WATER_LIGHT_ETA * WATER_LIGHT_ETA);
  const float2 reflected = float2((WATER_LIGHT_ETA * cosine - inside) / (WATER_LIGHT_ETA * cosine + inside),
                                  (WATER_LIGHT_ETA * inside - cosine) / (WATER_LIGHT_ETA * inside + cosine));
  const float3 down = refract(-to_sun, normal, WATER_LIGHT_ETA);
  return float3(down.xz / -down.y, cosine / normal.y * (1.f - 0.5f * dot(reflected, reflected)));
}

// A wave map's texel (normal.x, -, normal.z, water) or its last mip's mean: its normal.
float3 WaveNormal(float4 wave) {
  const float2 slope = wave.xz / wave.w;
  return float3(slope.x, sqrt(max(1.f - dot(slope, slope), 0.01f)), slope.y);
}

// The light the waves let in on the mean, of the widest level that holds water: 1 in the slices.
float LightBrought(Texture2DArray<float4> bends) {
  float4 mean = (float4)0.f;
  [loop] for (uint level = WATER_LIGHT_LEVELS; level > 0u && mean.w <= 0.f; --level) {
    if (levels[level - 1u].w > 0.f) mean = bends.Load(int4(0, 0, level - 1u, WATER_LIGHT_LAST_MIP));
  }
  return mean.z / max(mean.w, 1e-7f);
}

#endif  // SRC_GAMES_TWATTILA_WATER_LIGHT_HLSLI_
