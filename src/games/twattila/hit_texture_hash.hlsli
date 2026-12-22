/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The content key of a hit materials' texture (hit_texture_pages.hpp): 64 bits over its mip 0's units as they lie in a page.
// Each unit hashed with its place by a form of pcg4d [Jarzynski and Olano 2020, "Hash Functions for GPU Rendering", JCGT 9(3)]
// whose four products take the values before the step (theirs take the ones just made), the hashes added up [OURS: Remix's
// XXH64 is serial, a CPU's; a sum takes the units in any order and a mip in parts].
#ifdef HIT_TEXTURE_UNORM_PAGE
Texture2D<float4> page : register(t0);
#else
Texture2D<uint4> page : register(t0);
#endif
RWStructuredBuffer<uint> hashes : register(u0);
cbuffer Constants : register(b0) {
  uint2 page_place;
  uint2 size;
  uint2 mip_place;  // of this part in the mip
  uint slot;
};

uint4 Pcg4d(uint4 v) {
  v = (v * 1664525u) + 1013904223u;
  v += v.yzxy * v.wxyz;
  v ^= v >> 16u;
  v += v.yzxy * v.wxyz;
  return v;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= size)) return;
#ifdef HIT_TEXTURE_UNORM_PAGE
  const uint4 unit = uint4((page.Load(uint3(page_place + id.xy, 0)) * 255.f) + 0.5f);
#else
  const uint4 unit = page.Load(uint3(page_place + id.xy, 0));
#endif
  const uint2 place = mip_place + id.xy;
  const uint4 hash = Pcg4d(Pcg4d(unit) ^ uint4(place, place.yx ^ 0x9E3779B9u));
  uint before;
  InterlockedAdd(hashes[(slot * 2u)], hash.x ^ hash.z, before);
  InterlockedAdd(hashes[(slot * 2u) + 1u], hash.y ^ hash.w, before);
}
