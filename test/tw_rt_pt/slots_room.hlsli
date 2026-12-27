/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Part slots (slots.hpp): every surface has one material, the test's (rt_material_hits.hlsli HIT_MATERIAL_ROOM).
#ifndef TEST_TW_RT_PT_SLOTS_ROOM_HLSLI_
#define TEST_TW_RT_PT_SLOTS_ROOM_HLSLI_

cbuffer HitsRoom : register(b0, space7) {
  float room_base;
  float room_opacity;
  uint room_kind;    // MATERIAL_KIND_*
  bool room_there;   // else a surface without a material, of the colour the builds without materials take
  float room_bent;   // radians the shading normal looks up from the triangle's
  float room_diffuse;
  float room_f0;
  float room_roughness;
  uint room_record;  // rt_scene.hlsli RECORD_*, slots.hlsl's
  bool room_unified;  // slots.hlsl: the slot's form
  uint room_samples;  // slots.hlsl: light samples a point
};

#if defined(SLOTS_PROBE)
// How wide the cone was at the first hit whose material was read (ReadHitMaterial's own number), and where that was.
static float room_first_width = -1.f;
static float3 room_first_place = 0.f;
#define RoomMaterial(place, face, material) RoomMaterialMet(place, face, cone_width, material)
#endif

bool RoomMaterialOf(float3 place, float3 face, out HitMaterial material) {
  material = (HitMaterial)0;
  material.there = room_there;
  material.kind = room_kind;
  material.alpha = 1.f;
  material.opacity = room_opacity;
  material.fade = 1.f;
  material.surface.base_colour = room_there ? room_base.xxx : HitAlbedo(place, face);
  material.surface.diffuse = room_there ? room_diffuse.xxx : material.surface.base_colour;
  material.surface.f0 = room_f0;
  material.surface.roughness = room_there ? room_roughness : 1.f;
  material.normals.face = face;
  material.normals.shading = (room_bent == 0.f) ? face : normalize(cos(room_bent) * face + sin(room_bent) * ((abs(face.y) < 0.9f) ? float3(0.f, 1.f, 0.f) : float3(0.f, 0.f, 1.f)));
  return true;
}
#if defined(SLOTS_PROBE)
bool RoomMaterialMet(float3 place, float3 face, float width_there, out HitMaterial material) {
  if (room_first_width < 0.f) {
    room_first_width = width_there;
    room_first_place = place;
  }
  return RoomMaterialOf(place, face, material);
}
#else
#define RoomMaterial RoomMaterialOf
#endif

#endif  // TEST_TW_RT_PT_SLOTS_ROOM_HLSLI_
