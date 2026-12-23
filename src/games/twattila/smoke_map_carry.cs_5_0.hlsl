/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp): the light carried away from the sun through each column's slices, in place
// [NVIDIA: Particle Shadow Mapping, "Step 3: Propagate Transmittances"]; columns without a puff stay 1 ["Coverage
// Optimization"]. R16G16_UNORM as R32_UINT: the one format every Direct3D 11 card reads and writes at once.
#include "./smoke_map.hlsli"

RWTexture2DArray<uint> slices : register(u0);

[numthreads(SMOKE_MAP_TILE, SMOKE_MAP_TILE, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID)  // group.z: the map
{
  if (slices[uint3(group.z * (g_smoke_map_size / SMOKE_MAP_TILE) + group.x, group.y, 0u)] != 0u) return;
  const uint first = SmokeLayer(group.z, 0u, g_smoke_slices);
  float light = 1.f;
  for (uint layer = first; layer < first + g_smoke_slices / 2u; ++layer) {
    const uint both = slices[uint3(id.xy, layer)];
    const float nearer = light * float(both & 0xFFFFu) / 65535.f;
    light = nearer * float(both >> 16u) / 65535.f;
    slices[uint3(id.xy, layer)] = uint(nearer * 65535.f + 0.5f) | (uint(light * 65535.f + 0.5f) << 16u);
  }
}
