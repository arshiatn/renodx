/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The torch rays' answer itself (rt_di_surface.hlsli DiVisible) at each pixel from its own start, as rt_di_initial and rt_neeat_first take it:
// DI_CONSERVATIVE the reuse passes' ray, without it the shading's and NEE-AT's.
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_camera.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_light_tiles.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_di_surface.hlsli"
RWTexture2D<uint> reached : register(u200);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  SceneRayFlags();
  const float4 position = positions[id.xy];
  reached[id.xy] = 0u;
  if (position.w <= 0.f) return;
  const float4 start_place = StartPlace(position);
  DrawnFace face = DrawnFaceAt(int2(id.xy), start_place);
  const float3 origin = PastHidden(start_place);
  face.lift = LiftOf(id.xy, false, face, origin - start_place.xyz);
  reached[id.xy] = DiVisible(origin, ListedLightOf(0u, false).place.xyz, face) ? 1u : 0u;
}
