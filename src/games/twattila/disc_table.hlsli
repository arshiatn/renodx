// The running sums disc_blur.hlsli reads: NVIDIA's Compute Filter sample, cs_sat_translate.hlsl (half the size) and cs_sat_sum.hlsl
// (sums inside blocks of 32) in one dispatch. A game's disc_table.cs_5_0.hlsl includes this file.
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
#ifndef SRC_TWATTILA_DISC_TABLE_HLSLI_
#define SRC_TWATTILA_DISC_TABLE_HLSLI_

#include "./disc_blur.hlsli"

#define DISC_ROWS 16  // cs_sat_sum's GROUP_SIZE

Texture2D<float4> t_picture : register(t0);
SamplerState s_linear_clamp : register(s2);
RWTexture2D<float4> u_table : register(u0);

cbuffer DiscTable : register(b1) {
  float2 g_picture_rect;       // the rendered part, pixels
  float2 g_picture_inv_size;   // 1 / the texture's size
}

groupshared float4 gs_sums[DISC_BLOCK * DISC_ROWS];

[numthreads(DISC_BLOCK, DISC_ROWS, 1)]
void main(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint3 id : SV_DispatchThreadID) {
  const uint index = thread.x + thread.y * DISC_BLOCK;
  // Four pixels' mean by one linear sample. Finite, as the game's own table (it caps at 100000).
  gs_sums[index] = clamp(t_picture.SampleLevel(s_linear_clamp, min(id.xy * 2.f + 1.f, g_picture_rect - 0.5f) * g_picture_inv_size, 0.f), 0.f, 65504.f);
  GroupMemoryBarrierWithGroupSync();
  if (thread.x == 0u) {
    float4 total = 0.f;
    [loop]
    for (uint i = 0u; i < DISC_BLOCK; ++i) {
      total += gs_sums[i + index];
      gs_sums[i + index] = total;
    }
  }
  GroupMemoryBarrierWithGroupSync();
  const uint2 column = uint2(group.x * DISC_COLUMNS, id.y);
  if (thread.x == 0u) u_table[column] = 0.f;
  u_table[column + uint2(thread.x + 1u, 0u)] = gs_sums[index];
}

#endif  // SRC_TWATTILA_DISC_TABLE_HLSLI_
