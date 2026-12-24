/*
* Copyright (c) 2014-2021, NVIDIA CORPORATION. All rights reserved.
*
* Permission is hereby granted, free of charge, to any person obtaining a
* copy of this software and associated documentation files (the "Software"),
* to deal in the Software without restriction, including without limitation
* the rights to use, copy, modify, merge, publish, distribute, sublicense,
* and/or sell copies of the Software, and to permit persons to whom the
* Software is furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included in
* all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

// The depth of field's layers (dof_layers.cs_5_0.hlsl: render size, jittered) kept over the frames at the display's size: NVIDIA Donut's
// temporal antialiasing (shaders/passes/taa_cs.hlsl of 2026-11, its callers' settings) in our own writing. Three changes, each marked:
// no PQ curve (the four numbers are 0 to 1, no light), whole pixels by floor, no motion outside the render size.
// [OURS OP-330: what rides along; the method is published, Unity HDRP keeps the circle of confusion so behind its upscalers]
Texture2D<float4> t_layers : register(t0);
Texture2D<float2> t_velocity : register(t1);  // the game's: clip space, now - before
Texture2D<float4> t_history : register(t2);
SamplerState s_border : register(s0);  // linear, black outside
RWTexture2D<float4> u_kept : register(u0);

cbuffer DofKeep : register(b0) {
  float2 g_render_size;
  float2 g_output_size;
  float2 g_jitter;             // how far the jitter moves the picture, render pixels, y down
  float g_new_frame_weight;    // 0.1; 1 without a history
}

#define GROUP 16
#define BLOCK (GROUP + 3)

groupshared float4 gs_layers[BLOCK][BLOCK];
groupshared float2 gs_motion[BLOCK][BLOCK];

float2 OutputToInput(int2 pixel) {
  return (float2(pixel) + 0.5f) * (g_render_size / g_output_size) - 0.5f + g_jitter;
}

void Preload(int2 slot, int2 pixel) {
  // Changed: Donut's PQ curve is left out; its max(L, 0) turns what is no number into 0, here the same.
  const float4 layers = t_layers[pixel];
  gs_layers[slot.y][slot.x] = ((asuint(layers) & 0x7F800000u) == 0x7F800000u) ? 0.f : saturate(layers);
  // Changed: the velocity has the display's size, and beside the render size's corner it is old. Donut's texture ends there and reads 0.
  const bool inside = all(pixel >= 0) && all(float2(pixel) < g_render_size);
  gs_motion[slot.y][slot.x] = inside ? (t_velocity[pixel] * float2(-0.5f, 0.5f) * g_render_size) : 0.f;
}

// History by Catmull-Rom's 4 x 4 texels in 9 linear reads.
float4 History(float2 position) {
  const float2 centre = floor(position - 0.5f) + 0.5f;
  const float2 f = saturate(position - centre);
  const float2 f2 = f * f;
  const float2 f3 = f2 * f;
  const float2 w0 = f2 - 0.5f * (f3 + f);
  const float2 w1 = 1.5f * f3 - 2.5f * f2 + 1.f;
  const float2 w3 = 0.5f * (f3 - f2);
  const float2 w2 = 1.f - w0 - w1 - w3;
  const float2 weights[3] = {w0, w1 + w2, w3};
  const float2 places[3] = {(centre - 1.f) / g_output_size, (centre + w2 / weights[1]) / g_output_size, (centre + 2.f) / g_output_size};
  float4 sum = 0.f;
  [unroll]
  for (uint x = 0; x < 3; ++x) {
    [unroll]
    for (uint y = 0; y < 3; ++y) {
      sum += t_history.SampleLevel(s_border, float2(places[x].x, places[y].y), 0.f) * (weights[x].x * weights[y].y);
    }
  }
  return max(0.f, sum);
}

[numthreads(GROUP, GROUP, 1)]
void main(int2 group : SV_GroupID, uint index : SV_GroupIndex, int2 pixel : SV_DispatchThreadID) {
  // Changed: floor. Cut toward 0, as the original has it, the first column and row read one texel before the block with a jitter above 0.
  const int2 base = int2(floor(OutputToInput(group * GROUP) - 1.f));
  // The group's 256 threads load its 19 x 19 texels in two turns.
  int2 slot = int2(index % BLOCK, index / BLOCK);
  if (slot.y < GROUP * GROUP / BLOCK) Preload(slot, base + slot);
  slot.y += GROUP * GROUP / BLOCK;
  if (slot.y < BLOCK) Preload(slot, base + slot);
  GroupMemoryBarrierWithGroupSync();

  const float2 place = OutputToInput(pixel);
  const int2 nearest = int2(round(place));
  const int2 corner = nearest - base - 1;
  float4 mean = 0.f;
  float4 squares = 0.f;
  float longest = -1.f;
  float2 motion = 0.f;
  [unroll]
  for (int y = 0; y <= 2; ++y) {
    [unroll]
    for (int x = 0; x <= 2; ++x) {
      const float4 layers = gs_layers[corner.y + y][corner.x + x];
      mean += layers;
      squares += layers * layers;
      const float2 candidate = gs_motion[corner.y + y][corner.x + x];
      if (dot(candidate, candidate) > longest) {
        longest = dot(candidate, candidate);
        motion = candidate;
      }
    }
  }
  mean /= 9.f;
  squares /= 9.f;
  const float4 spread = sqrt(max(0.f, squares - mean * mean));

  float4 kept = gs_layers[corner.y + 1][corner.x + 1];
  motion *= g_output_size / g_render_size;
  const float2 source = float2(pixel) + motion + 0.5f;
  if (g_new_frame_weight < 1.f && all(source > 0.f) && all(source < g_output_size)) {
    const float4 history = min(mean + spread, max(mean - spread, History(source)));
    const float2 aside = place - float2(nearest);
    const float sample_weight = saturate(1.f - (g_output_size.x / g_render_size.x) * dot(aside, aside));
    kept = lerp(history, kept, saturate(max(smoothstep(0.f, 1.f, length(motion)), sample_weight) * g_new_frame_weight));
  }
  u_kept[pixel] = kept;
}
