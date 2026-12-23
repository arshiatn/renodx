/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Frame generation's distortion field (frame_generation.hpp KeepHaze): the output pass with the game's Distortion on reads the
// finished picture at uv + the heat haze's offset, so its pixels no longer stand where the depth and the motion are.
// xy: from a pixel of the bent picture to the same point unbent, the tone mappers' own offset
// (t02_0xFEA9F9E2.ps_4_0.hlsl "Distortion") [AMD: Cauldron2 lensdistortion.h GenerateDistortionField, where its tone mapper reads
// minus the pixel's uv; NV: Streamline sl_core_types.h kBufferTypeBidirectionalDistortionField RG, "distorted pixel to undistorted
// pixel displacement"].
// zw: from an unbent pixel to where the bent picture shows it (BA), by NVIDIA's iteration for a distortion without a closed
// inverse, with its constants [NV: Streamline ProgrammingGuideDLSS_G.md 5.4 iterativeInverseDistortion].
// Both in parts of the whole picture, x right, y down, as the motion with its scale.
#include "./render_scale.hlsli"

cbuffer haze_pass : register(b0) {
  float strength;  // the Distortion slider
}

Texture2D<float4> haze : register(t0);
SamplerState haze_sampler : register(s0);  // the output pass's own
RWTexture2D<float4> field : register(u0);

static const float NEUTRAL = 0.498039216f;
static const float SCALE = 0.0199999996f;

float2 HazeOffset(float2 uv) {
  float2 size;
  haze.GetDimensions(size.x, size.y);
  return (haze.SampleLevel(haze_sampler, RenderShareUv(uv, size), uv.y).xy - NEUTRAL) * SCALE * strength;
}

// The squared distance between `unbent` and the point that the bent picture shows at `bent`.
float Loss(float2 bent, float2 unbent) {
  const float2 miss = unbent - (bent + HazeOffset(bent));
  return dot(miss, miss);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  static const float STEP = 1e-6f;
  static const float FLAT = 1e-6f;
  static const int ITERATIONS = 5;
  uint2 size;
  field.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float2 uv = (id.xy + 0.5f) / size;
  const float2 offset = HazeOffset(uv);

  float2 bent = uv - offset;
  [loop]
  for (int iteration = 0; iteration < ITERATIONS; ++iteration) {
    const float2 slope = {(Loss(bent + float2(STEP * 0.5f, 0.f), uv) - Loss(bent - float2(STEP * 0.5f, 0.f), uv)) / STEP,
                          (Loss(bent + float2(0.f, STEP * 0.5f), uv) - Loss(bent - float2(0.f, STEP * 0.5f), uv)) / STEP};
    const float steepness = dot(slope, slope);
    if (steepness < FLAT) break;
    bent -= Loss(bent, uv) * slope / steepness;
  }
  field[id.xy] = float4(offset, bent - uv);
}
