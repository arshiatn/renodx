/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp): the particles streamed out (rt_core.hpp CaptureParticles; a draw holds its
// whole list, nearly all without opacity) that show, as the game's own cards facing the sun (smoke_card.hlsli), their count
// in the draw's arguments.
#include "./smoke_cards.hlsli"
#include "./smoke_card.hlsli"

StructuredBuffer<SmokeView> view : register(t1);
RWStructuredBuffer<SmokeCardPuff> puffs : register(u0);  // past its end: writes dropped, the extra vertices read opacity 0
RWByteAddressBuffer arguments : register(u1);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  const SmokeView map = view[0];
  if (id.x >= g_smoke_particles || map.radius == 0.f) return;
  const SmokeCard card = ReadSmokeCard(id.x, map.toward_sun, -map.right, map.up);  // -right: the game's axes are left-handed
  // As smoke_map_list: less than 0.05 m^2 of full opacity (g_smoke_least) shows no shadow, fading in up to twice that.
  if (!(card.weight > g_smoke_least)) return;
  uint index = 0u;
  arguments.InterlockedAdd(0u, 1u, index);
  SmokeCardPuff puff;
  puff.place = float3(dot(card.middle, map.right), dot(card.middle, map.up), dot(card.middle, map.toward_sun));
  puff.opacity = card.opacity * saturate(card.weight / g_smoke_least - 1.f);
  puff.side = float2(dot(card.side, map.right), dot(card.side, map.up));
  puff.height = float2(dot(card.up, map.right), dot(card.up, map.up));
  puff.cell = card.cell;
  puff.next_cell = card.next_cell;
  puff.radius = sqrt(length(card.side) * length(card.up));
  // Without the bit the game draws no picture.
  const bool pictured = (EmitterBehaviour(particles[id.x * 3u + 2u].w).x & 0x20000u) != 0u;
  puff.slice = pictured ? (float(card.slice) + min(card.mix, 0.999f)) : -1.f;
  puffs[index] = puff;
}
