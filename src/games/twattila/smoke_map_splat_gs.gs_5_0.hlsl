/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp): a puff's quad facing the sun, in the slices of each map it goes through [NVIDIA:
// Particle Shadow Mapping, "Step 2: Voxelize Transmittances"], and the columns it may touch in the first layer ["Coverage
// Optimization"]. Through all of its slices, not its middle's alone: a sphere from where the light enters to where it leaves
// [Salvi et al. 2010, Adaptive Volumetric Shadow Maps, 3.1], as the rays have it (dlaa_helper/rt_scene.hlsli
// SmokeTransmittance). In one slice its shade ended in a straight line across the ground it stands on.
// CMake's shader rule takes no gs_ target: after a change run from the repository's root
// bin\fxc.exe src\games\twattila\smoke_map_splat_gs.gs_5_0.hlsl -T gs_5_0 -E main /O3 /Qstrip_reflect /nologo /Vn __smoke_map_splat_gs /Fh src\games\twattila\smoke_map_splat_gs.h
#include "./smoke_map.hlsli"

StructuredBuffer<SmokeView> view : register(t1);

// Of a puff in a map; one through more layers skips every second, third .. of them [OURS OP-252: the segment is published, Direct3D 11
// wants a fixed most of vertices; 8: 0.0014 off the rays in a puff, 4: 0.0020, no limit: 0.0003].
static const uint MOST_QUADS = 8u;

struct Puff
{
  float4 place_radius : TEXCOORD0;
  float opacity : TEXCOORD1;
};

struct Corner
{
  float4 position : SV_Position;
  float2 disk : TEXCOORD0;                  // from the puff's middle, in its radii
  nointerpolation float4 puff : TEXCOORD1;  // its opacity (0: the first layer); then where the layer's two slices begin, meet and
                                            // end, away from the sun from its middle, in its radii
  uint layer : SV_RenderTargetArrayIndex;
};

void Quad(float2 low, float2 high, float4 puff, uint layer, inout TriangleStream<Corner> quads)
{
  for (uint index = 0u; index < 4u; ++index) {
    const float2 side = float2(index & 1u, index >> 1u);
    Corner corner;
    corner.position = float4(lerp(low, high, side) / float(g_smoke_map_size) * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.f, 1.f);
    corner.disk = (side * 2.f - 1.f) * SMOKE_CORE;
    corner.puff = puff;
    corner.layer = layer;
    quads.Append(corner);
  }
  quads.RestartStrip();
}

[maxvertexcount(4 + 4 * MOST_QUADS)]
[instance(SMOKE_MAPS)]
void main(point Puff puff[1], uint map : SV_GSInstanceID, inout TriangleStream<Corner> quads)
{
  const SmokeView smoke = view[map];
  if (smoke.radius == 0.f || puff[0].place_radius.w <= 0.f || puff[0].opacity <= 0.f) return;
  const float size = float(g_smoke_map_size);
  const float2 middle = (puff[0].place_radius.xy - smoke.corner) / smoke.texel;
  const float reach = SMOKE_CORE * puff[0].place_radius.w / smoke.texel;
  const float2 low = middle - reach;
  const float2 high = middle + reach;
  const float slice = 2.f * smoke.radius / float(g_smoke_slices);
  const float centre = (smoke.start - puff[0].place_radius.z) / slice;
  const float radius = puff[0].place_radius.w / slice;
  const float last_layer = float(g_smoke_slices / 2u - 1u);
  const float nearest = floor((centre - radius) * 0.5f);
  // Past the map's far end nothing lies behind it.
  if (any(high <= 0.f) || any(low >= size) || nearest > last_layer) return;
  // What is nearer the sun than the map: in its first slice, it dims all of the map.
  const uint first_layer = uint(max(nearest, 0.f));
  const uint end_layer = uint(clamp(floor((centre + radius) * 0.5f), 0.f, last_layer));
  const uint step = (end_layer - first_layer) / MOST_QUADS + 1u;
  [loop]
  for (uint layer = first_layer; layer <= end_layer; layer += step) {
    float3 edges = (float3(2u * layer, 2u * layer + step, 2u * layer + 2u * step) - centre) / radius;
    edges.x = (layer == 0u) ? -1.f : edges.x;
    Quad(low, high, float4(puff[0].opacity, edges), SmokeLayer(map, 2u * min(layer + step / 2u, end_layer), g_smoke_slices), quads);
  }
  const float2 first = float2(float(map * (g_smoke_map_size / SMOKE_MAP_TILE)), 0.f);
  Quad(first + floor(clamp(low, 0.f, size) / float(SMOKE_MAP_TILE)), first + ceil(clamp(high, 0.f, size) / float(SMOKE_MAP_TILE)), 0.f, 0u, quads);
}
