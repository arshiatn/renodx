/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tw_bounce_history_round's host for the Checkerboard kind (run.ps1 amendment 2): one surface, each texel its own pixel
// (scale 1), the camera panning 0.37 texel a frame (each texel's history read bilinear from 0.37 texel to its left), the
// distance the trace stores (the length of the view position, as the test's traced alpha). The trace's own hooks: a
// radius under a texel (its Checkerboard branch is the only one the kind runs), a 16 x 16 view.
float3 BounceViewPositionAt(int2 pixel, float depth) {
  return float3(float2(pixel) + 0.5f, 4.f);
}

float3 BouncePrevious(float3 position) {
  return float3(position.xy - float2(0.37f, 0.f), length(position));
}

float BouncePixelsPerMetre(float distance) {
  return 1.f / distance;
}

float2 BounceViewportSize() {
  return float2(16.f, 16.f);
}
