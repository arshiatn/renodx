/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The test's materials (rt_material_hits.hlsli HIT_MATERIAL_ROOM): plates that stand across the way, known by their distance; all else is a
// grey wall.
cbuffer Room : register(b1, space12) {
  float4 plates[8];         // xyz the base colour, w the alpha
  float4 plate_cuts[8];     // x its place on z, y what the game's cut leaves (under 0: nothing), z the same of a blade seen edge-on, w 0: its texture is not on the card
  float4 plate_surfaces[8];  // x the roughness, y 1: a leaf, z its shine head on (F0)
};

bool RoomMaterial(float3 place, float3 face, out HitMaterial material) {
  material = (HitMaterial)0;
  material.there = true;
  material.kind = MATERIAL_KIND_RIGID;
  material.alpha = 1.f;
  material.opacity = 0.5f;
  material.fade = 1.f;
  material.normals.face = face;
  material.normals.shading = face;
  material.surface.base_colour = 0.5f;
  material.surface.roughness = 1.f;
  [unroll]
  for (uint index = 0u; index < 8u; ++index) {
    if (plates[index].w == 0.f || abs(place.z - plate_cuts[index].x) > 0.01f) continue;
    material.surface.base_colour = plates[index].xyz;
    material.surface.roughness = plate_surfaces[index].x;
    material.surface.f0 = plate_surfaces[index].z;
    if (plate_surfaces[index].y != 0.f) material.kind = MATERIAL_KIND_LEAF;
    material.layer_known = plate_cuts[index].w != 0.f;
    material.layer_alpha = plates[index].w;
    material.layer_left = plate_cuts[index].y;
    material.layer_edge = plate_cuts[index].z;
  }
  material.surface.diffuse = material.surface.base_colour;
  return true;
}
