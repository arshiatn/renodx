/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila ray tracing (rt_core.hpp, Smoke Shadows), in rt_smoke.cs_5_0.hlsl's place where the stream holds the cards too: the lit
// particles streamed out since the last trace as the game's own cards facing the sun (smoke_card.hlsli), two triangles (six texels)
// a card, after the frame's captures: a smoke capture (RT_SMOKE, RT_SMOKE_CARDS) whose particles dim the helper's rays
// (dlaa_helper/rt_smoke_rays.hlsli). The corners' w: the card's picture (smoke_words.hlsli). The quad lies the radius of its soft
// sphere toward the sun of its middle: all a soft sphere can shadow is behind
// it. Only particles with opacity over area enough to show take a quad; a second dispatch (y 0) empties those left (a NaN x,
// which DXR skips). rt_smoke_least: past the room the smallest shadows give way (rt_core.hpp), fading in up to twice that.
// With RT_SMOKE_PIECE (rt_smoke_cards_piece.cs_5_0.hlsl): as rt_smoke.cs_5_0.hlsl's.
#include "./smoke_card.hlsli"
#include "./smoke_words.hlsli"
Texture2D<float4> sun : register(t1);     // texel 0: toward the sun (w 0: none yet)
#if defined(RT_SMOKE_PIECE)
RWByteAddressBuffer vertices : register(u0);
#else
RWTexture2D<float4> vertices : register(u0);
#endif
RWBuffer<uint> quads_taken : register(u1);

cbuffer rt_smoke : register(b0)
{
  uint4 rt_smoke;  // x the first vertex, y the particles (0: the second dispatch), z the texture's width, w the quads
  float rt_smoke_least;   // the opacity over area a particle needs for a quad
  uint rt_smoke_picture;  // hit_textures id of the game's first particle picture (0: none: a disc)
}

static const float2 CORNERS[6] = {float2(-1.f, -1.f), float2(1.f, -1.f), float2(1.f, 1.f),
                                  float2(-1.f, -1.f), float2(1.f, 1.f), float2(-1.f, 1.f)};

void WriteCorner(uint quad, uint corner, float4 vertex)
{
  const uint texel = rt_smoke.x + quad * 6u + corner;
#if defined(RT_SMOKE_PIECE)
  vertices.Store4(texel * 16u, asuint(vertex));
#else
  vertices[uint2(texel % rt_smoke.z, texel / rt_smoke.z)] = vertex;
#endif
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (rt_smoke.y == 0u) {
    if (id.x >= rt_smoke.w || id.x < quads_taken[0]) return;
    [unroll]
    for (uint corner = 0u; corner < 6u; ++corner) {
      WriteCorner(id.x, corner, asfloat(0x7FC00000u).xxxx);
    }
    return;
  }
  if (id.x >= rt_smoke.y) return;
  const float4 toward_sun = sun.Load(int3(0, 0, 0));
  const float3 normal = normalize(toward_sun.xyz);
  if (toward_sun.w == 0.f || !all(isfinite(normal))) return;
  const float3 right = SmokeRight(normal);
  const SmokeCard card = ReadSmokeCard(id.x, normal, right, cross(right, normal));
  // Less than 0.05 m^2 of full opacity (a 0.25 m square, or 1 m^2 at 5%): no shadow anyone sees.
  if (!(card.weight >= rt_smoke_least)) return;
  uint quad = 0u;
  InterlockedAdd(quads_taken[0], 1u, quad);
  if (card.other_rule) InterlockedAdd(quads_taken[1], 1u);
  if (quad >= rt_smoke.w) return;
  SmokeWords smoke = (SmokeWords)0;
  smoke.cell = card.cell;
  smoke.next_cell = card.next_cell;
  smoke.mix = card.mix;
  smoke.opacity = card.opacity * saturate(card.weight / rt_smoke_least - 1.f);
  smoke.radius = sqrt(length(card.side) * length(card.up));
  // Without the bit the game draws no picture (smoke_cards_list.cs_5_0.hlsl).
  const bool pictured = (EmitterBehaviour(particles[id.x * 3u + 2u].w).x & 0x20000u) != 0u;
  smoke.picture = !pictured ? SMOKE_WHOLE : (rt_smoke_picture == 0u) ? 0u : rt_smoke_picture + card.slice;
  smoke.kind = card.kind;
  smoke.pivot = card.pivot;
  smoke.colour = card.colour;
  smoke.glow = card.glow;
  smoke.sun = card.sun;
  smoke.own_light = card.own_light;
  uint words[6];
  PackSmokeWords(smoke, words);
  [unroll]
  for (uint corner = 0u; corner < 6u; ++corner) {
    const float2 at = CORNERS[corner];
    WriteCorner(quad, corner, float4(card.middle + normal * smoke.radius + card.side * at.x + card.up * at.y, asfloat(words[corner])));
  }
}
