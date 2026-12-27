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
};

bool RoomMaterial(float3 place, float3 face, out HitMaterial material) {
  material = (HitMaterial)0;
  const bool wall = abs(face.z) > 0.5f;
  material.there = true;
  material.kind = MATERIAL_KIND_RIGID;
  material.alpha = 1.f;
  material.opacity = 1.f;
  material.fade = 1.f;
  material.surface.base_colour = wall ? room_base : 0.f;
  material.surface.diffuse = wall ? room_diffuse : 0.f;
  material.surface.f0 = wall ? room_f0 : 0.f;
  material.surface.roughness = wall ? room_roughness : 1.f;
  material.normals.face = face;
  material.normals.shading = wall ? room_normal : face;
  return true;
}

#endif  // TEST_TW_RT_PT_HITS_ROOM_HLSLI_
