/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's one dispatch: LobeNormal at each triple, its mirror's height over the plane from the normal as it is and as the
// guides' 16-bit texture holds it (cut off, as a typed store does it on the card, and to the nearest), and the lobe's alpha at the
// 256 values of an 8-bit roughness guide.
#include "../../src/games/twattila/dlaa_helper/rt_lobe_normal.hlsli"
#include "../../src/games/twattila/rr_specular.hlsli"

struct Triple {
  float3 plane;
  float3 normal;
  float3 view;
};

struct Answer {
  float3 normal;
  float alpha;
  float3 heights;
};

StructuredBuffer<Triple> triples : register(t0);
RWStructuredBuffer<Answer> answers : register(u0);

float MirrorHeight(Triple triple, float3 normal) {
  return dot(triple.plane, reflect(-triple.view, normal));
}

[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID) {
  uint count, stride;
  triples.GetDimensions(count, stride);
  if (id >= count) return;
  const Triple triple = triples[id];
  Answer answer;
  answer.normal = LobeNormal(triple.normal, triple.plane, triple.view);
#if defined(MUTANT_NARROW_LOBE)
  answer.alpha = ReflectAlphaOf((id & 255u) / 255.f, false);  // today's lobe
#else
  answer.alpha = ReflectAlphaOf((id & 255u) / 255.f, true);
#endif
  const float3 cut = f16tof32(f32tof16(answer.normal));
  const float3 next = f16tof32(f32tof16(answer.normal) + 1u);  // away from 0
  const float3 nearest = select(abs(answer.normal - next) < abs(answer.normal - cut), next, cut);
  answer.heights = float3(MirrorHeight(triple, answer.normal), MirrorHeight(triple, normalize(cut)), MirrorHeight(triple, normalize(nearest)));
  answers[id] = answer;
}
