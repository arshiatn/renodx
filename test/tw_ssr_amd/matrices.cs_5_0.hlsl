/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// test/tw_ssr_amd: the camera and the settings as ssr_amd.hlsli makes them of the game's constants. Rows 4 a matrix, one matrix a column.
#include "../../src/games/twattila/ssr_amd.hlsli"

RWTexture2D<float4> t_rw_rows : register(u0);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  if (pixel.x >= 6u || pixel.y >= 4u) return;
  const float4x4 matrices[6] = {InvViewProjection(), Projection(), InvProjection(), ViewMatrix(), InvView(), PrevViewProjection()};
  t_rw_rows[pixel] = matrices[pixel.x][pixel.y];
}
