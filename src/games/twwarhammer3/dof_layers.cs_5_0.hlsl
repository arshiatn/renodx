/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the depth of field needs of a pixel once it stands behind the upscaler, at the render size, before dof_keep filters it over the
// frames: r the background's blur size, g the foreground's, b 1 in the background's layer, a the fog's blur size (battlefog00's second
// target). Bound as dofcoc00 has them: its depths, camera, constants and focus.
#include "./dof_layers.hlsli"

Texture2D<float2> t_fog_blur : register(t1);
RWTexture2D<float4> u_layers : register(u1);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  float2 rect;
  u_layers.GetDimensions(rect.x, rect.y);
  if (any(id.xy >= (uint2)rect)) return;
  float2 image_size;
  t_depth.GetDimensions(image_size.x, image_size.y);
  const DofSplit split = SplitDepthOfField(id.xy, rect, image_size);
  u_layers[id.xy] = float4(split.background, split.foreground, split.is_background ? 1.f : 0.f, t_fog_blur.Load(int3(id.xy, 0)).x);
}
