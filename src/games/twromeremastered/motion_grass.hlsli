/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the game's grass depth shaders read (motion_grass_*.vs), and last frame's wind.
#ifndef SRC_GAMES_TWROMEREMASTERED_MOTION_GRASS_HLSLI_
#define SRC_GAMES_TWROMEREMASTERED_MOTION_GRASS_HLSLI_

cbuffer GameCamera : register(b5)
{
  float4 g_camera_rows[12];  // rows 8-11: the view-projection, with the jitter
};
// Rows 0 and 2: which blades stand (the camera's place, the thinning); 1, 3 (but y, the height) and 4: the wind.
cbuffer GameGrass : register(b0)
{
  float4 g_grass[5];
};
cbuffer LastGrass : register(b10)
{
  float4 g_last_grass[5];
};
bool SameWind()
{
  return all(g_grass[1] == g_last_grass[1]) && all(g_grass[3].xzw == g_last_grass[3].xzw) && all(g_grass[4].xy == g_last_grass[4].xy);
}

struct GrassKind {
  uint4 rows[2];
};
StructuredBuffer<uint> t_t0 : register(t0);  // blades
StructuredBuffer<uint> t_t1 : register(t1);  // height map
StructuredBuffer<GrassKind> t_t2 : register(t2);
Texture2D<float4> t_t5 : register(t5);  // ground normals
Texture2D<float4> t_t6 : register(t6);  // ground heights
SamplerState s1 : register(s1);

uint Width(Texture2D<float4> image)
{
  uint width;
  uint height;
  image.GetDimensions(width, height);
  return width;
}

#endif  // SRC_GAMES_TWROMEREMASTERED_MOTION_GRASS_HLSLI_
