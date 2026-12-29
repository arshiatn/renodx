/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's NEE-AT at a cloth a path meets, for tests.cpp's part 5: its wall (x 6, y 0 to 4, z 1 to 7) facing +x, torches on both sides.
// LeafPick: the torch light the helper's UnseenLight gives there (rt_path.hlsli, or a copy with a fault: LEAF_PATHS), the pixel's tile list
// and votes in use. LeafTruth: what its mean must be, in its own words: every torch from both sides, the front's light by what the cloth
// does not let through and the back's by what it does [NV: RTXPT PathTracer/BSDFs/BxDF.hlsli:215-222, :845-846], each of 16 x 16 even points
// of RTXPT's own SphereLight::CalcSample by a ray that starts on the point's side [NV: RTXPT PathTracer/PathTracerNEE.hlsli:173-189].
#include LEAF_PATHS

RWTexture2D<float4> leaf_light : register(u0, space9);
static const float3 LEAF_NORMAL = float3(1.f, 0.f, 0.f);
static const float3 LEAF_COLOUR = float3(0.9f, 0.5f, 0.2f);

struct LeafPlace {
  float3 front;
  float3 behind;
};

LeafPlace LeafPlaceOf(uint2 pixel) {
  const float3 position = float3(6.f, 0.05f + 3.9f * (pixel.y + 0.5f) / height, 1.05f + 5.9f * (pixel.x + 0.5f) / width);
  LeafPlace place;
  place.front = LeavingOrigin(position, LEAF_NORMAL, 7.f);  // 7: the wall's largest coordinate
  place.behind = LeavingOrigin(position, -LEAF_NORMAL, 7.f);
  return place;
}

[numthreads(8, 8, 1)]
void LeafPick(uint3 id : SV_DispatchThreadID) {
  SceneRayFlags();
  const LeafPlace place = LeafPlaceOf(id.xy);
  path_place = NO_PATH;
  path_place.pixel = id.xy;
  path_place.cone.width = 0.f;  // near the screen: the tile's list is asked too
  leaf_light[id.xy] = float4(UnseenLight(place.front, place.behind, LEAF_NORMAL, LEAF_COLOUR, SurfaceTransmittance(RECORD_THIN), uint4(id.xy, frame, DIM_PATH_LIGHTS)), 1.f);
}

[numthreads(8, 8, 1)]
void LeafTruth(uint3 id : SV_DispatchThreadID) {
  SceneRayFlags();
  const LeafPlace place = LeafPlaceOf(id.xy);
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, 12345u + frame, DIM_DI_INITIAL));
  float3 light = 0.f;
  [loop]
  for (uint torch_index = 0u; torch_index < listed_lights; ++torch_index) {
    const ListedLight torch = ListedLightOf(torch_index, false);
    const bool real = (torch.kind & TORCH_REAL) != 0u;
    const float3 to_centre = torch.place.xyz - place.front;
    SphereLight sphere = (SphereLight)0;
    sphere.position = torch.place.xyz;
    sphere.radius = real ? sqrt(TorchSeenRadiusSquared(dot(to_centre, to_centre), light_size)) : light_size;
    const float2 turn = float2(NeeatRandom(rng), NeeatRandom(rng));
    float3 seen = 0.f;
    [loop]
    for (uint ray = 0u; ray < 256u; ++ray) {
      const float3 aim = sphere.CalcSample((float2(ray % 16u, ray / 16u) + turn) / 16.f, place.front).Position;
      float3 direction;
      float light_distance;
      float3 in_front;
      float3 at_back;
      if (real) {
        in_front = RealListedLightArriving(torch, place.front, LEAF_NORMAL, aim, direction, light_distance);
        at_back = RealListedLightArriving(torch, place.front, -LEAF_NORMAL, aim, direction, light_distance);
      } else {
        in_front = ListedLightArriving(torch_index, place.front, LEAF_NORMAL, direction, light_distance);
        at_back = ListedLightArriving(torch_index, place.front, -LEAF_NORMAL, direction, light_distance);
      }
      const float3 given = in_front * (1.f - THIN_TRANSMITTANCE) + at_back * THIN_TRANSMITTANCE;
      if (!any(given > 0.f)) continue;
      const float3 to_aim = aim - place.front;
      const float aim_distance = length(to_aim);
      if (!NEE_OCCLUDED((to_aim.x < 0.f) ? place.behind : place.front, to_aim / aim_distance, VisibilityReach(aim_distance, REUSE_RAY_OFFSET), PATH_RAYS_UNTIL_ROUND_2)) seen += given;
    }
    light += seen / 256.f;
  }
  leaf_light[id.xy] = float4(LEAF_COLOUR * light, 1.f);
}
