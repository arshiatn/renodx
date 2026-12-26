/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Route (b) of the hit materials' textures (hit_texture_pages.hpp): a mip of a game texture read through the game's own view
// and stored as 8-bit codes in a page. The view hands back linear light where it is an _SRGB one, so that is encoded again
// (the helper's view has the game view's encoding). On route (a) an A8 texture's mips alone, which D3D11 does not copy into R8.
#ifdef HIT_TEXTURE_ARRAY
Texture2DArray<float4> source : register(t0);
#else
Texture2D<float4> source : register(t0);
#endif
RWTexture2D<uint4> page : register(u0);
cbuffer Constants : register(b0) {
  uint2 source_place;
  uint source_mip;
  uint source_slice;
  uint2 page_place;
  uint2 size;
  uint flags;  // 1: encode sRGB, 2: the alpha alone
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= size)) return;
#ifdef HIT_TEXTURE_ARRAY
  float4 value = source.Load(uint4(source_place + id.xy, source_slice, source_mip));
#else
  float4 value = source.Load(uint3(source_place + id.xy, source_mip));
#endif
  if ((flags & 2u) != 0u) value = value.wwww;
  if ((flags & 1u) != 0u) {
    // IEC 61966-2-1.
    value.rgb = (value.rgb <= 0.0031308f) ? (value.rgb * 12.92f) : ((1.055f * pow(abs(value.rgb), 1.f / 2.4f)) - 0.055f);
  }
  page[page_place + id.xy] = uint4((saturate(value) * 255.f) + 0.5f);
}
