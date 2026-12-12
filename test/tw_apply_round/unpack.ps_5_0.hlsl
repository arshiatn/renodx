/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tw_apply_round: a multisampled texture's samples side by side ((width x samples) x height, x * samples + sample).
Texture2DMS<float4> t_samples : register(t0);

cbuffer unpack : register(b0) {
  uint4 samples;  // x the sample count
};

float4 main(float4 position : SV_Position) : SV_Target {
  const int2 at = int2(position.xy);
  return t_samples.Load(int2(at.x / int(samples.x), at.y), at.x % int(samples.x));
}
