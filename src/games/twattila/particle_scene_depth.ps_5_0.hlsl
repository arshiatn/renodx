/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The scene's depth (t53) into the addon's depth-stencil for the particles drawn at full size (particle_layer.hpp).
Texture2D<float> t_depth : register(t53);

float main(float4 v0 : SV_Position0) : SV_Depth {
  return t_depth.Load(int3(v0.xy, 0));
}
