/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's part S: every surface has one material, the test's (rt_material_hits.hlsli HIT_MATERIAL_ROOM).
#ifndef TEST_TW_SHARC_UPDATE_SLOTS_HLSLI_
#define TEST_TW_SHARC_UPDATE_SLOTS_HLSLI_

cbuffer Slots : register(b1, space7) {
  float slots_base;
  float slots_opacity;
  uint slots_kind;   // MATERIAL_KIND_*
  float slots_bent;  // radians between the shading normal and the triangle's
  bool slots_there;
  float slots_base_2;  // every second square's of 2 cm (0: one colour)
};

bool RoomMaterial(float3 place, float3 face, out HitMaterial material) {
  material = (HitMaterial)0;
  material.there = slots_there;
  material.kind = slots_kind;
  material.alpha = 1.f;
  material.opacity = slots_opacity;
  material.fade = 1.f;
  const int3 square = int3(floor(place * 50.f));
  const float base = (slots_base_2 > 0.f && ((square.x + square.y + square.z) & 1) != 0) ? slots_base_2 : slots_base;
  material.surface.base_colour = base;
  material.surface.diffuse = base;
  material.surface.roughness = 1.f;
  material.normals.face = face;
  material.normals.shading = cos(slots_bent) * face + sin(slots_bent) * normalize(cross(face, (abs(face.y) < 0.9f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f)));
  return true;
}

#endif  // TEST_TW_SHARC_UPDATE_SLOTS_HLSLI_
