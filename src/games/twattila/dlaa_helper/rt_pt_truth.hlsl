/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's ReSTIR PT module, tests only: this frame's shown light added to a sum on the card, after the final pass
// (R-2560). A picture's truth is thousands of frames of new paths, too many to write out one by one. The sum has two halves,
// four frames in turn each, so that both hold every phase of a camera's jitter and of a light that turns with the frame's
// last two bits; where they agree within their noise the sum is judged as the truth.
#include "./rt_rtxdi_pt_bridge.hlsli"

// Two entries a pixel, one a half: the sum of the light, and w the sum of its luminance's square.
RWStructuredBuffer<float4> pt_truth : register(u161);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(bounce_width, bounce_height))) return;
  const float3 light = bounce[pixel].rgb;
  const float luminance = RTXDI_Luminance(light);
  pt_truth[(pixel.y * bounce_width + pixel.x) * 2u + ((g_Const.runtime.frameIndex >> 2) & 1u)] += float4(light, luminance * luminance);
}
