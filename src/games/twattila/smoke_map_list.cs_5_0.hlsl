/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp): the particles streamed out (rt_core.hpp CaptureParticles; a draw holds its
// whole list, nearly all without opacity) that show, as the puffs the maps draw, their count in the draw's arguments.
#include "./smoke_map.hlsli"

Buffer<float4> particles : register(t0);  // three a particle: centre, colour and opacity, size (xy) and emitter (w)
StructuredBuffer<SmokeView> view : register(t1);
RWStructuredBuffer<SmokePuff> puffs : register(u0);  // past its end: writes dropped, the extra vertices read radius 0
RWByteAddressBuffer arguments : register(u1);
#include "./smoke_slices.hlsli"

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  const SmokeView map = view[0];
  if (id.x >= g_smoke_particles || map.radius == 0.f) return;
  const float3 centre = particles[id.x * 3u].xyz;
  const float opacity = saturate(particles[id.x * 3u + 1u].w);
  const float4 size = particles[id.x * 3u + 2u];
  const float radius = 0.5f * sqrt(max(size.x * size.y, 0.f));
  // As rt_smoke: less than 0.05 m^2 of full opacity (g_smoke_least) (arrows' trails) shows no shadow, fading in up to twice that.
  const float weight = opacity * radius * radius * 4.f;
  if (!(weight > g_smoke_least) || !all(isfinite(centre))) return;
#ifndef SMOKE_MAP_WITHOUT_BEHAVIOURS  // Rome II: its smoke effects' quads hold no emitter, and no slice 1 / 7 is among them
  // Diffuse slices 1 (sparks / rain / snow) and 7 (blood / desert storm / fog) cast none.
  if (DiffuseSlice1Or7(size.w)) return;
#endif
  uint index = 0u;
  arguments.InterlockedAdd(0u, 1u, index);
  SmokePuff puff = (SmokePuff)0;
  puff.place = float3(dot(centre, map.right), dot(centre, map.up), dot(centre, map.toward_sun));
  puff.radius = radius;
  puff.opacity = opacity * saturate(weight / g_smoke_least - 1.f);
  puffs[index] = puff;
}
