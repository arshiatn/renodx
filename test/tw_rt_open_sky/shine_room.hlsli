/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Part 35's rooms (rt_material_hits.hlsli HIT_MATERIAL_ROOM): what a ray meets, without the game's files. Walls are red, the ground and
// a ceiling grey.
#ifndef TEST_TW_RT_OPEN_SKY_SHINE_ROOM_HLSLI_
#define TEST_TW_RT_OPEN_SKY_SHINE_ROOM_HLSLI_

cbuffer ShineRoom : register(b0, space7) {
  uint room_light;   // 0: the path's own; 1: stripes across z; 2: even
  float room_level;
  uint room_mirrors;  // of the walls: 0 none; 1: those past x = 0; 2: all; 3: as 1, with a matte coat
};

bool RoomMaterial(float3 place, float3 face, out HitMaterial material) {
  material = (HitMaterial)0;
  material.there = true;
  material.alpha = 1.f;
  material.opacity = 1.f;
  material.fade = 1.f;
  material.surface.base_colour = (abs(face.y) > 0.5f) ? float3(0.5f, 0.5f, 0.5f) : float3(0.8f, 0.1f, 0.05f);
  material.surface.diffuse = material.surface.base_colour;
  material.surface.f0 = 0.f;
  material.surface.roughness = 1.f;
  if (room_mirrors != 0u && abs(face.y) < 0.5f && (place.x > 0.f || room_mirrors == 2u)) {
    material.surface.base_colour = (room_mirrors == 3u) ? 0.3f : 0.f;
    material.surface.diffuse = material.surface.base_colour;
    material.surface.f0 = (room_mirrors == 3u) ? 0.5f : 1.f;
    material.surface.roughness = 0.f;
  }
  material.normals.face = face;
  material.normals.shading = face;
  return true;
}

// The light of a first hit where the test gives it, the same to both requests.
float3 RoomLight(float3 place) {
  return room_level * ((room_light == 1u && frac(place.z * 0.5f) < 0.3f) ? 4.f : 1.f);
}

#endif  // TEST_TW_RT_OPEN_SKY_SHINE_ROOM_HLSLI_
