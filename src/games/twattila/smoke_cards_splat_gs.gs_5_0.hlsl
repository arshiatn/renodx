/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp): as smoke_map_splat_gs (its notes hold here), a puff as the game's own card
// (smoke_card.hlsli).
// CMake's shader rule takes no gs_ target: after a change run from the repository's root
// bin\fxc.exe src\games\twattila\smoke_cards_splat_gs.gs_5_0.hlsl -T gs_5_0 -E main /O3 /Qstrip_reflect /nologo /Vn __smoke_cards_splat_gs /Fh src\games\twattila\smoke_cards_splat_gs.h
#include "./smoke_cards.hlsli"

StructuredBuffer<SmokeCardPuff> puffs : register(t0);
StructuredBuffer<SmokeView> view : register(t1);

struct Corner
{
  float4 position : SV_Position;
  float4 picture : TEXCOORD0;                    // where in its cell and in the next one
  nointerpolation float3 opacity : TEXCOORD1;    // the cells' mix and the picture's slice after it (0: the first layer)
  float2 across : TEXCOORD2;                     // -1 to 1 over the card
  nointerpolation float3 edges : TEXCOORD3;      // where the layer's two slices begin, meet and end, away from the sun from the
                                                 // puff's middle, in its radii
  uint layer : SV_RenderTargetArrayIndex;
};

float4 MapPosition(float2 at)
{
  return float4(at / float(g_smoke_map_size) * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.f, 1.f);
}

static const uint MOST_QUADS = 8u;  // as smoke_map_splat_gs

[maxvertexcount(4 + 4 * MOST_QUADS)]
[instance(SMOKE_MAPS)]
void main(point uint index[1] : TEXCOORD0, uint map : SV_GSInstanceID, inout TriangleStream<Corner> quads)
{
  const SmokeCardPuff puff = puffs[index[0]];
  const SmokeView smoke = view[map];
  if (smoke.radius == 0.f || puff.opacity <= 0.f) return;
  const float size = float(g_smoke_map_size);
  const float2 middle = (puff.place.xy - smoke.corner) / smoke.texel;
  const float2 side = puff.side / smoke.texel;
  const float2 height = puff.height / smoke.texel;
  const float2 low = middle - abs(side) - abs(height);
  const float2 high = middle + abs(side) + abs(height);
  const float slice = 2.f * smoke.radius / float(g_smoke_slices);
  const float centre = (smoke.start - puff.place.z) / slice;
  const float radius = puff.radius / slice;
  const float last_layer = float(g_smoke_slices / 2u - 1u);
  const float nearest = floor((centre - radius) * 0.5f);
  // Past the map's far end nothing lies behind it.
  if (any(high <= 0.f) || any(low >= size) || nearest > last_layer || radius <= 0.f) return;
  // What is nearer the sun than the map: in its first slice, it dims all of the map.
  const uint first_layer = uint(max(nearest, 0.f));
  const uint end_layer = uint(clamp(floor((centre + radius) * 0.5f), 0.f, last_layer));
  const uint step_layers = (end_layer - first_layer) / MOST_QUADS + 1u;
  Corner corner = (Corner)0;
  corner.opacity = float3(puff.opacity, frac(puff.slice), floor(puff.slice));
  uint vertex;
  [loop]
  for (uint layer = first_layer; layer <= end_layer; layer += step_layers) {
    corner.edges = (float3(2u * layer, 2u * layer + step_layers, 2u * layer + 2u * step_layers) - centre) / radius;
    corner.edges.x = (layer == 0u) ? -1.f : corner.edges.x;
    corner.layer = SmokeLayer(map, 2u * min(layer + step_layers / 2u, end_layer), g_smoke_slices);
    for (vertex = 0u; vertex < 4u; ++vertex) {
      const float2 at = float2(vertex & 1u, vertex >> 1u);
      const float2 step = puff.cell.zw * float2(at.x, 1.f - at.y);
      corner.position = MapPosition(middle + side * (at.x * 2.f - 1.f) + height * (at.y * 2.f - 1.f));
      corner.picture = float4(puff.cell.xy, puff.next_cell) + step.xyxy;
      corner.across = at * 2.f - 1.f;
      quads.Append(corner);
    }
    quads.RestartStrip();
  }
  const float2 first = float2(float(map * (g_smoke_map_size / SMOKE_MAP_TILE)), 0.f);
  const float2 first_low = first + floor(clamp(low, 0.f, size) / float(SMOKE_MAP_TILE));
  const float2 first_high = first + ceil(clamp(high, 0.f, size) / float(SMOKE_MAP_TILE));
  corner.opacity = 0.f;  // the first layer
  corner.layer = 0u;
  for (vertex = 0u; vertex < 4u; ++vertex) {
    corner.position = MapPosition(lerp(first_low, first_high, float2(vertex & 1u, vertex >> 1u)));
    quads.Append(corner);
  }
}
