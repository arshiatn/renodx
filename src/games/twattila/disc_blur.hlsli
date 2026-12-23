// The mean of a picture over a disc whose radius may differ at every pixel, without noise: each row of the disc is one span of a
// table of running sums.
// The table: NVIDIA's Compute Filter sample (D3D samples 1.2, ComputeFilter\src\shaders\cs_sat_translate.hlsl, cs_sat_sum.hlsl):
// half the picture's size (here sampled in the middle of each four pixels), sums inside blocks of 32 texels; her "offset" values stay
// apart (her page's cure for the lost precision of bright pictures), as each block's last column. Here a row's sums only: her second
// half (the columns) makes boxes, a disc needs rows.
// The disc by rows: Kosloff, Tao, Barsky, "Depth of Field Postprocessing For Layered Scenes Using Constant-Time Rectangle Spreading",
// UCB/EECS-2008-187, constant-intensity PSFs of arbitrary shape; GPU Gems 3 chapter 8.5 (nonrectangular regions, Glassner 1986).
//
// Copyright (c) 2014, NVIDIA CORPORATION. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
//  * Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
//  * Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//  * Neither the name of NVIDIA CORPORATION nor the names of its
//    contributors may be used to endorse or promote products derived
//    from this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ``AS IS'' AND ANY
// EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR
// CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
// EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
// PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
// PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
// OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
#ifndef SRC_TWATTILA_DISC_BLUR_HLSLI_
#define SRC_TWATTILA_DISC_BLUR_HLSLI_

#define DISC_BLOCK 32  // cs_sat_sum's WARP_SIZE
#define DISC_COLUMNS (DISC_BLOCK + 1)  // a block's 0 first, its total last: the two texels around an end are its own
// Picture pixels: below it the rows are read off the picture. [OURS OP-250: her switch is at 1.5 texels with 5 linear taps, 21 % off on
// leaves at 2 pixels; the half-size table is 5 to 40 % off there below 4]
#define DISC_TABLE_RADIUS 4.f

// Half the disc's mean width in the part t0 to t1 of a row (from the disc's centre), by Simpson's rule: the width at the part's middle
// alone is up to 10% off below 1 pixel. As a product: radius^2 - t^2 is not 0 at the rim (a fused multiply-add keeps one square's
// rounding), its root 0.001 pixels: 3% beside a spark.
float DiscHalfWidth(float radius, float t0, float t1) {
  const float3 t = float3(t0, 0.5f * (t0 + t1), t1);
  return dot(sqrt(max((radius - t) * (radius + t), 0.f)), float3(1.f, 4.f, 1.f) / 6.f);
}

// rgb and a: means over the disc's part inside `size`. `centre`, `radius`, `size` in picture pixels.
float4 DiscMeanPicture(Texture2D<float4> picture, float2 centre, float radius, float2 size) {
  float4 sum = 0.f;
  float area = 0.f;
  const float last_row = min(centre.y + radius, size.y);
  [loop]
  for (float row = max(floor(centre.y - radius), 0.f); row < last_row; ++row) {
    const float t0 = max(row - centre.y, -radius);
    const float t1 = min(min(row + 1.f, size.y) - centre.y, radius);  // `size` may end inside a row
    const float half_width = DiscHalfWidth(radius, t0, t1);
    const float x0 = max(centre.x - half_width, 0.f);
    const float x1 = min(centre.x + half_width, size.x);
    [loop]
    for (float column = floor(x0); column < x1; ++column) {
      sum += picture.Load(int3(column, row, 0)) * ((min(column + 1.f, x1) - max(column, x0)) * (t1 - t0));
    }
    area += (x1 - x0) * (t1 - t0);
  }
  return sum / max(area, 0.000001f);
}

// The same off the table. `centre`, `radius`, `size` in table texels (half the picture's); `block_count`: blocks in a row.
float4 DiscMeanTable(Texture2D<float4> table, float2 centre, float radius, float2 size, float block_count) {
  float4 sum = 0.f;
  float area = 0.f;
  const float last_row = min(centre.y + radius, size.y);
  [loop]
  for (float row = max(floor(centre.y - radius), 0.f); row < last_row; ++row) {
    const float t0 = max(row - centre.y, -radius);
    const float t1 = min(min(row + 1.f, size.y) - centre.y, radius);  // `size` may end inside a row
    const float half_width = DiscHalfWidth(radius, t0, t1);
    const float2 x = float2(max(centre.x - half_width, 0.f), min(centre.x + half_width, size.x));
    const float2 block = min(floor(x * (1.f / DISC_BLOCK)), block_count - 1.f);
    // Each end lies between two sums of its block. Two loads: a linear sampler's 8-bit weights show beside a spark.
    const float2 offset = x - block * DISC_BLOCK;  // 0 to 32 texels
    const float2 texel = min(floor(offset), DISC_BLOCK - 1.f);
    const float2 part = offset - texel;
    const int2 column = block * DISC_COLUMNS + texel;
    const float4 start = table.Load(int3(column.x, row, 0));
    const float4 end = table.Load(int3(column.y, row, 0));
    const float4 start_step = table.Load(int3(column.x + 1, row, 0)) - start;
    const float4 end_step = table.Load(int3(column.y + 1, row, 0)) - end;
    // The whole sums' difference first, it is exact: a spark before the span is in all of them, and a rounding of its size shows where the
    // coverage is thin (0.14 %).
    const bool crosses = block.x < block.y;
    precise float4 span = end;
    [branch]
    if (crosses) span = table.Load(int3(block.x * DISC_COLUMNS + DISC_BLOCK, row, 0));
    span -= start;
    span -= start_step * part.x;
    span += end_step * part.y;
    if (crosses) span += end;
    [loop]
    for (float between = block.x + 1.f; between < block.y; ++between) {
      span += table.Load(int3(between * DISC_COLUMNS + DISC_BLOCK, row, 0));
    }
    sum += span * (t1 - t0);
    area += (x.y - x.x) * (t1 - t0);
  }
  return sum / max(area, 0.000001f);
}

#endif  // SRC_TWATTILA_DISC_BLUR_HLSLI_
