/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the rays of the see-through layers are asked with (see_through.hpp, dlaa_bridge.h rt_see_through): the nearest layer's alpha and the game's
// depth behind it, and an answer that says there is none, which stays where the helper traces nothing.

Texture2D<float> scene_depth : register(t0);
Texture2D<float2> layer_alpha : register(t1);
RWTexture2D<float4> answer : register(u0);
RWTexture2D<unorm float2> shared_alpha : register(u1);
RWTexture2D<float> shared_depth : register(u2);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  answer[id.xy] = float4(0.f, 0.f, 0.f, -1.f);
  shared_alpha[id.xy] = layer_alpha.Load(int3(id.xy, 0));
  shared_depth[id.xy] = scene_depth.Load(int3(id.xy, 0));
}
