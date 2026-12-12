/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tw_apply_round: each sample's light d from a (width x samples) x height table (x * samples + sample).
Texture2D<float4> t_values : register(t0);

cbuffer fill : register(b0) {
  uint4 samples;  // x the sample count
};

float4 main(float4 position : SV_Position, uint sample_index : SV_SampleIndex) : SV_Target {
  const int2 pixel = int2(position.xy);
  return t_values.Load(int3(pixel.x * int(samples.x) + int(sample_index), pixel.y, 0));
}
