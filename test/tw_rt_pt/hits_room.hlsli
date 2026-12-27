/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Part hits (hits.hpp): the wall has the test's material, the ground is black (rt_material_hits.hlsli HIT_MATERIAL_ROOM).
#ifndef TEST_TW_RT_PT_HITS_ROOM_HLSLI_
#define TEST_TW_RT_PT_HITS_ROOM_HLSLI_

cbuffer HitsRoom : register(b0, space7) {
  float3 room_normal;  // the wall's shading normal
  float room_base;     // the base colour whole
  float room_diffuse;
  float room_f0;
  float room_roughness;
  float room_split;  // toward -x from here on the wall is plaster
  uint room_kind;    // MATERIAL_KIND_*
  float room_opacity;
};

bool RoomMaterial(float3 place, float3 face, out HitMaterial material) {
  material = (HitMaterial)0;
  const bool wall = abs(face.z) > 0.5f;
  const bool plaster = wall && place.x < room_split;
  material.there = true;
  material.kind = (wall && !plaster) ? room_kind : MATERIAL_KIND_RIGID;
  material.alpha = 1.f;
  material.opacity = room_opacity;
  material.fade = 1.f;
  material.surface.base_colour = wall ? room_base : 0.f;
  material.surface.diffuse = wall ? room_diffuse : 0.f;
  material.surface.f0 = wall ? room_f0 : 0.f;
  material.surface.roughness = wall ? room_roughness : 1.f;
  if (plaster) {
    material.surface.base_colour = 0.5f;
    material.surface.diffuse = 0.5f;
    material.surface.f0 = 0.f;
    material.surface.roughness = 1.f;
  }
  material.normals.face = face;
  material.normals.shading = (wall && !plaster) ? room_normal * ((face.z < 0.f) ? 1.f : -1.f) : face;
  return true;
}

#endif  // TEST_TW_RT_PT_HITS_ROOM_HLSLI_
