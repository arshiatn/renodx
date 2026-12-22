/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The light buffer's content into its new RGBA16F twin (light_bounce.hpp SwitchTwin): a copy command does not cross the
// two formats. Alpha 1, as the game's R11G11B10_FLOAT buffer reads.
Texture2D<float4> t_light : register(t0);
RWTexture2D<float4> u_twin : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  u_twin[id.xy] = float4(t_light.Load(int3(id.xy, 0)).rgb, 1.f);
}
