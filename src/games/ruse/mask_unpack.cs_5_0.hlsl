/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A cut-out's mask (bridge_replay.hpp UnpackMasks): mask_copy's four texels a pixel into a texture of its own size, one channel.
Texture2D<float4> packed_texels : register(t0);
RWTexture2D<unorm float> mask : register(u0);

[numthreads(8, 8, 1)]
void main(uint2 texel : SV_DispatchThreadID) {
  mask[texel] = packed_texels.Load(int3(texel.x / 4u, texel.y, 0))[texel.x % 4u];
}
