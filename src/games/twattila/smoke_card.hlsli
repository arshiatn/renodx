/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SMOKE_CARD_HLSLI_
#define SRC_GAMES_TWATTILA_SMOKE_CARD_HLSLI_

// A streamed particle's card as the game's own geometry shader builds it (vfx 0x6B5F2587 gs_main), for any viewer: the sun
// (the light as the camera [NV: Particle Shadow Mapping, Bavoil and Jansen, GDC 2013]).
Buffer<float4> particles : register(t0);  // three a particle: centre, age | colour, opacity | size, scale, emitter
Buffer<float4> cards : register(t2);      // three a particle: cell's corner, size | cos, sin, next cell's corner | their mix, velocity
#include "./smoke_slices.hlsli"

// The game's geometry shader's cb2: an emitter's pivot (xy), mode (z) and stretch (w).
cbuffer cb_vfx_gs_translation : register(b4)
{
  float4 vs_translation_params[512];
}

// The pixel shader's ps_lighting_legacy_params (its cb6 from register 1536): x and y not 0
// in a lit one: added to the scene, blocks nothing here. (On the screen what is under 0.1 opaque still blocks as smoke, less and
// less up to 0.2.)
cbuffer cb_vfx_ps_legacy : register(b5)
{
  float4 ps_lighting_legacy_params[512];
}

// Its ps_lighting_params (from register 2048, byte 32768): x density, y glow, z and w the shares of its two phase functions.
cbuffer cb_vfx_ps_lighting : register(b6)
{
  float4 ps_lighting_params[512];
}

#define SMOKE_FREE 0u   // turns to the viewer
#define SMOKE_AXIS 1u   // turns round its long axis
#define SMOKE_FIXED 2u  // stands in the world

struct SmokeCard
{
  float3 middle;
  float opacity;     // before the picture: up to 1.2, cut to 1 only after it
  float3 side;       // half the card, along u
  uint kind;
  float3 up;         // half the card, against v
  float weight;      // opacity over area, m^2
  float3 colour;
  uint slice;        // of the game's particle pictures
  float4 cell;       // corner, size
  float2 next_cell;
  float mix;
  float2 pivot;      // the particle's place on its card, 0 to 1 along side and up
  float glow;
  float sun;         // the share of the sun's light it takes on, a mean over all sides
  float own_light;   // the strength of the light of its own colour
  bool other_rule;   // the game lights it by its older rule (ps_lighting_legacy_params.x)
};

// `toward` the viewer, `right` and `up` its axes across it, left-handed as the game's camera: up = cross(right, toward).
SmokeCard ReadSmokeCard(uint index, float3 toward, float3 right, float3 up)
{
  const uint first = index * 3u;
  const float3 centre = particles[first].xyz;
  const float4 colour = particles[first + 1u];
  const float4 size = particles[first + 2u];
  const float4 turn = cards[first + 1u];
  const float4 last = cards[first + 2u];
  const uint emitter = min((uint)size.w, 511u);
  const uint4 behaviour = behaviour_mask[emitter];
  const float4 translation = vs_translation_params[emitter];
  const uint mode = (uint)translation.z;
  const float3 velocity = last.yzw;
  const float speed = length(velocity);

  SmokeCard card = (SmokeCard)0;
  card.kind = SMOKE_FREE;
  float3 x = right;
  float3 y = up;
  if ((behaviour.x & 256u) != 0u) {
    if (mode == 1u) {  // upright, turning round the vertical
      y = float3(0.f, 1.f, 0.f);
      card.kind = SMOKE_AXIS;
    } else if (mode == 2u) {  // flat on the ground
      x = float3(1.f, 0.f, 0.f);
      y = float3(0.f, 0.f, 1.f);
      card.kind = SMOKE_FIXED;
    }
  } else if ((behaviour.x & 512u) != 0u) {  // along the velocity, longer the faster
    const float3 along = velocity / max(speed, 1e-6f);  // none: no card (the game's own is NaN then)
    const float longer = 1.f + speed * translation.w / size.z;
    const float2 ground = along.xz * rsqrt(max(dot(along.xz, along.xz), 1e-12f));
    card.kind = SMOKE_FIXED;
    if (mode == 2u) {
      const float3 across = cross(toward, along);
      x = across * rsqrt(max(dot(across, across), 1e-12f));
      y = along * longer;
      card.kind = SMOKE_AXIS;
    } else if (mode == 5u) {  // facing the viewer, as long as the velocity looks from there
      const float3 across = cross(toward, along);
      const float sine = length(across);
      x = lerp(right, across / max(sine, 1e-6f), min(sine * 100.f, 1.f));
      y = normalize(cross(x, toward));
      const float seen = longer * dot(along, y);
      if (seen >= 1.f) {  // its true axis: the same outline from here, and any other viewer finds it (upright flames)
        y = along * longer;
        card.kind = SMOKE_AXIS;
      } else {
        card.kind = SMOKE_FREE;
      }
    } else {
      x = (mode == 0u) ? float3(ground.y, 0.f, -ground.x) : (mode == 1u) ? float3(0.f, 1.f, 0.f) : float3(-ground.y, 0.f, ground.x);
      y = ((mode == 0u) ? along : (mode == 1u) ? float3(-ground.x, 0.f, -ground.y) : (mode == 3u) ? float3(0.f, 1.f, 0.f)
                                                                                                 : float3(ground.x, 0.f, ground.y)) * longer;
    }
  }
  // A turned card's edge is not its axis any more: it turns freely.
  if (card.kind == SMOKE_AXIS && abs(turn.y) > 0.01f) card.kind = SMOKE_FREE;
  const float3 side = (x * turn.x + y * turn.y) * size.x;
  const float3 height = (y * turn.x - x * turn.y) * size.y;
  card.middle = centre + side * (0.5f - translation.x) + height * (0.5f - translation.y);
  card.side = side * 0.5f;
  card.up = height * 0.5f;
  card.pivot = translation.xy;
  const bool lit = (behaviour.x & 0x00200000u) != 0u;
  const float4 legacy = ps_lighting_legacy_params[emitter];
  card.opacity = (lit && legacy.x != 0.f && legacy.y != 0.f) ? 0.f : colour.a;
  card.weight = saturate(card.opacity) * size.x * size.y;
  card.colour = colour.rgb;
  // The light the game's pixel shader gives it (vfx00 0xACE33D5D.hlsl:659-687), the sun's part as its mean over all sides [NV: RTX
  // Remix a437ee8 resolve.slangh:158-176 lights a particle the same from every side]: both phase functions' means, and the mean
  // of exp(-thickness x (1 - cosine) / 2), what is thin enough for the plain colour. Without the lit bit (0x200000) its picture
  // as it is: 1.
  const float4 lighting = ps_lighting_params[emitter];
  const float phases = max(lighting.z + lighting.w, 1e-6f);
  const float phase = 0.0795774683f * (lighting.z + lighting.w * (1.f - legacy.w) / max(1.f + legacy.w, 1e-3f)) / phases;
  const float thickness = max(phases * lighting.x * size.x, 1e-3f);
  card.sun = lerp(phase, 1.f, (1.f - exp(-thickness)) / thickness);
  card.own_light = lit ? max(legacy.z, 0.f) : 1.f;
  card.other_rule = lit && legacy.x != 0.f;
  card.glow = lit ? max(lighting.y, 0.f) : 0.f;
  card.slice = behaviour.y;
  card.cell = cards[first];
  card.next_cell = turn.zw;
  card.mix = saturate(last.x);
  // As the game: nothing up to 0.01 opaque. Neither a billboard nor along the velocity: a screen-space one, not in the world.
  if (!(colour.a > 0.01f) || (behaviour.x & (256u | 512u)) == 0u) card.weight = 0.f;
  if (((behaviour.x & 768u) == 512u && speed == 0.f) || !all(isfinite(card.middle)) || !all(isfinite(card.side)) || !all(isfinite(card.up))
      || DiffuseSlice1Or7(size.w)) {
    card.weight = 0.f;
  }
  return card;
}

#endif  // SRC_GAMES_TWATTILA_SMOKE_CARD_HLSLI_
