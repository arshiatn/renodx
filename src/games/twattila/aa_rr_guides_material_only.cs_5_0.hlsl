/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The stencil byte of each pixel, the game's lighting model, into `material_id` (light_bounce.hpp WriteMaterial), as
// RTXPT's G-buffer holds an 8-bit shader id [NV: RTXPT GBufferBindings.hlsli:30, :41-46, :61-63]: light_bounce_composite
// reads it while the depth-stencil texture is the game's target again.
Texture2D<uint2> t_stencil : register(t0);  // X24_TYPELESS_G8_UINT: the stencil in g
RWTexture2D<uint> u_material : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  u_material[id.xy] = t_stencil.Load(int3(id.xy, 0)).g;
}
