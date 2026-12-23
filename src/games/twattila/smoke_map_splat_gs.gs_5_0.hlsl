/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp): a puff's quad facing the sun, in the slice of each map that holds its middle
// [NVIDIA: Particle Shadow Mapping, "Step 2: Voxelize Transmittances"], and the columns it may touch in the first layer
// ["Coverage Optimization"].
// CMake's shader rule takes no gs_ target: after a change run from the repository's root
// bin\fxc.exe src\games\twattila\smoke_map_splat_gs.gs_5_0.hlsl -T gs_5_0 -E main /O3 /Qstrip_reflect /nologo /Vn __smoke_map_splat_gs /Fh src\games\twattila\smoke_map_splat_gs.h
#include "./smoke_map.hlsli"

StructuredBuffer<SmokeView> view : register(t1);

struct Puff
{
  float4 place_radius : TEXCOORD0;
  float opacity : TEXCOORD1;
};

struct Corner
{
  float4 position : SV_Position;
  float2 disk : TEXCOORD0;
  nointerpolation float opacity : TEXCOORD1;
  nointerpolation uint channel : TEXCOORD2;  // the slice's in its layer; 2: the first layer
  uint layer : SV_RenderTargetArrayIndex;
};

void Quad(float2 low, float2 high, float opacity, uint channel, uint layer, inout TriangleStream<Corner> quads)
{
  for (uint index = 0u; index < 4u; ++index) {
    const float2 side = float2(index & 1u, index >> 1u);
    Corner corner;
    corner.position = float4(lerp(low, high, side) / float(g_smoke_map_size) * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.f, 1.f);
    corner.disk = side * 2.f - 1.f;
    corner.opacity = opacity;
    corner.channel = channel;
    corner.layer = layer;
    quads.Append(corner);
  }
  quads.RestartStrip();
}

[maxvertexcount(8)]
[instance(SMOKE_MAPS)]
void main(point Puff puff[1], uint map : SV_GSInstanceID, inout TriangleStream<Corner> quads)
{
  const SmokeView smoke = view[map];
  if (smoke.radius == 0.f || puff[0].place_radius.w <= 0.f) return;
  const float size = float(g_smoke_map_size);
  const float2 middle = (puff[0].place_radius.xy - smoke.corner) / smoke.texel;
  const float reach = puff[0].place_radius.w / smoke.texel;
  const float2 low = middle - reach;
  const float2 high = middle + reach;
  // Nearer the sun than the map: its first slice, it dims all of the map. Past its far end nothing lies behind it.
  const float slice = floor((smoke.start - puff[0].place_radius.z) / (2.f * smoke.radius) * float(g_smoke_slices));
  if (any(high <= 0.f) || any(low >= size) || slice >= float(g_smoke_slices)) return;
  const uint index = uint(max(slice, 0.f));
  Quad(low, high, puff[0].opacity, index & 1u, SmokeLayer(map, index, g_smoke_slices), quads);
  const float2 first = float2(float(map * (g_smoke_map_size / SMOKE_MAP_TILE)), 0.f);
  Quad(first + floor(clamp(low, 0.f, size) / float(SMOKE_MAP_TILE)), first + ceil(clamp(high, 0.f, size) / float(SMOKE_MAP_TILE)), 1.f, 2u, 0u, quads);
}
