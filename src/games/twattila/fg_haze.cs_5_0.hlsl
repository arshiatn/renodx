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
// zw: from an unbent pixel to where the bent picture shows it (BA): NVIDIA's first guess, the pixel minus the offset read there,
// repeated with the offset read at the last guess [PAPER: Bowles et al. 2012, "Iterative Image Warping", Computer Graphics Forum
// 31(2), its fixed point iteration]. Not the guide's own loop [NV: Streamline ProgrammingGuideDLSS_G.md 5.4
// iterativeInverseDistortion, "users should verify its suitability"]: it stops at a loss slope of 1e-3, up to 5e-4 of the picture or
// 2 pixels at 4K, and its gradient step is finer than the filter's: DLSS's whole generated picture came out 3.5 x worse than without a
// field (test/tw_fg_pictures).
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

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  // Each read shrinks the miss by the haze's slope (0.3 in the test: under the half floats' step after 6); past a slope of 1, where the
  // haze folds the picture and there is no way there, it stays within one longest offset.
  static const int READS = 8;
  uint2 size;
  field.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float2 uv = (id.xy + 0.5f) / size;
  const float2 offset = HazeOffset(uv);

  float2 bent = uv - offset;
  [loop]
  for (int read = 1; read < READS; ++read) bent = uv - HazeOffset(bent);
  field[id.xy] = float4(offset, bent - uv);
}
