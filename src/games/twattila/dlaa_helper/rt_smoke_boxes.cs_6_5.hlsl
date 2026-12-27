/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The smoke's boxes for the rays that do not go toward the sun (rt_smoke_rays.hlsli SmokeAlong): one a quad
// of rt_smoke's round the particle's place, half a side the way to the card's farthest corner, so that the card stays inside however
// it turns [NV: RTX Remix a437ee8 rtx_accel_manager.cpp:1900-1902: "to be fully conservative" the diagonal; her longer half cuts
// corners, which her round pictures leave empty: the game also draws whole cards (SMOKE_WHOLE)].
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
  const SmokeWords smoke = SmokeWordsOf(smoke_record, id.x);
  const SmokeQuad card = SmokeQuadAt(smoke_record, id.x, smoke, normalize(sun[uint2(0, 0)].xyz));
  const float3 to_middle = SmokeToMiddle(card, smoke.pivot);
  const float2 far_corner = 1.f + abs(1.f - 2.f * smoke.pivot);  // from the place, in halves of the card
  // And never less than the way to an edge and past it by the card's soft sphere: a ray that starts there and goes on along the card still has
  // a part of it ahead (SmokeAhead).
  const float2 squares = float2(dot(card.side, card.side), dot(card.up, card.up));
  const float2 past_edge = abs(1.f - 2.f * smoke.pivot) * sqrt(squares) + sqrt(squares + smoke.radius * smoke.radius);
  // An empty quad's corners are NaN: so is its box's MinX, which DXR takes for none. The last term: a card that leans.
  const float half_side = sqrt(max(dot(squares, far_corner * far_corner), max(past_edge.x * past_edge.x, past_edge.y * past_edge.y))
                               + 2.f * abs(dot(card.side, card.up)) * far_corner.x * far_corner.y);
  boxes_written.Store3(id.x * 24u, asuint(card.middle - to_middle - half_side));
  boxes_written.Store3(id.x * 24u + 12u, asuint(card.middle - to_middle + half_side));
}
