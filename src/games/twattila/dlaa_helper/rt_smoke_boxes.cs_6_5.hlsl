/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The smoke's boxes for the rays that do not go toward the sun (rt_smoke_rays.hlsli SmokeAlong): one a quad
// of rt_smoke's round the particle's place, half a side the card's longer half [NV: RTX Remix a437ee8
// rtx_accel_manager.cpp:1845-1925] and the way from that place to its middle (0 for all but a few flames), so that the card
// stays inside however it turns.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_smoke_boxes.h -Vn RT_SMOKE_BOXES
#define SMOKE_READ
#include "./rt_scene.hlsli"

RWByteAddressBuffer boxes_written : register(u0, space1);  // ROOT_SCRATCH, as rt_scene_data's pool: D3D12_RAYTRACING_AABB, 24 bytes

cbuffer Dispatch : register(b1) {
  uint smoke_record;  // the smoke's own instance's (rt_d3d12.hpp: smoke_record + sun_cards_count)
  uint smoke_quads;
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= smoke_quads) return;
  const SmokeWords smoke = SmokeWordsOf(records[smoke_record], id.x);
  const SmokeQuad card = SmokeQuadAt(smoke_record, id.x, smoke, normalize(sun[uint2(0, 0)].xyz));
  const float3 to_middle = SmokeToMiddle(card, smoke.pivot);
  // An empty quad's corners are NaN: so is its box's MinX, which DXR takes for none.
  const float half_side = sqrt(max(dot(card.side, card.side), dot(card.up, card.up))) + length(to_middle);
  boxes_written.Store3(id.x * 24u, asuint(card.middle - to_middle - half_side));
  boxes_written.Store3(id.x * 24u + 12u, asuint(card.middle - to_middle + half_side));
}
