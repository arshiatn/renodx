/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Part water_way (water_way.hpp): matte surfaces of one colour under a height and of another over it (rt_material_hits.hlsli HIT_MATERIAL_ROOM).
#ifndef TEST_TW_RT_PT_WATER_ROOM_HLSLI_
#define TEST_TW_RT_PT_WATER_ROOM_HLSLI_

cbuffer HitsRoom : register(b0, space7) {
  float room_bed;     // the base colour under room_height
  float room_land;    // and over it
  float room_height;
};

bool RoomMaterial(float3 place, float3 face, out HitMaterial material) {
  material = (HitMaterial)0;
  material.there = true;
  material.kind = MATERIAL_KIND_RIGID;
  material.alpha = 1.f;
  material.opacity = 1.f;
  material.fade = 1.f;
  material.surface.base_colour = (place.y < room_height) ? room_bed : room_land;
  material.surface.diffuse = material.surface.base_colour;
  material.surface.roughness = 1.f;
  material.normals.face = face;
  material.normals.shading = face;
  return true;
}

#endif  // TEST_TW_RT_PT_WATER_ROOM_HLSLI_
