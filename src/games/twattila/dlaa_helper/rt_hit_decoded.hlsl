/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Recorder builds' check of a path's hit (rt_hit_read.hpp, test/tw_placed_materials cells decoded and counted): for each asked ray what
// READ_HIT_MATERIAL, the paths' own, makes of the surface it meets.
// Build (build.ps1, recorder builds): dxc -T cs_6_6 -D PATH_REGIR -D RT_HIT_MATERIALS -Fh rt_hit_decoded.h -Vn RT_HIT_DECODED.
#define PT_LAST_SCENE_BUILD
#define HIT_DECODED
#include "./rt_path.hlsli"
// Its one ray is a query of its own, which skips the flat soldiers' boxes: no hit of it is a card's.
#undef HIT_CARD
#define HIT_CARD(query) NO_CARD

// rt_hit_read.hpp's.
struct Ray {
  float3 origin;
  float reach;
  float3 direction;
  uint last_scene;  // 1: asked as of last frame's scene, whose place in the TLAS is another thing's here; more: the cone's angle, a float's bits
};
struct Decoded {
  float3 colour;  // tw_rt_material/bench.hpp Result, whole
  float alpha;
  float3 normal;
  float gloss;
  float3 specular;
  float reflectance;
  float3 f0;
  float cut_off;
  float3 base;
  float metalness;
  float3 surface_f0;
  float roughness;
  float3 face;
  uint state;  // DECODED_*
  float3 shading;
  uint form;
  float opacity;  // HitMaterial::opacity
  uint2 unused;
  uint met_numbers;  // of FADE_NUMBERS pixels, how many meet something along the ray as the rays' own alpha test has it
  uint4 finest;  // the finest mip on the card of the colour map, the normal map, slice 2 of the decals' colours and of their normals; NO_MIP: none there
};
static const uint DECODED_MET = 1u;
static const uint DECODED_THERE = 2u;    // HitMaterial::there
static const uint DECODED_MISSING = 4u;  // a texture the game binds is not on the card yet
static const uint DECODED_ASKED = 8u;    // a ray had to ask the alpha test: no opaque triangle, no micromap's opaque part
static const uint NO_MIP = 0xFFFFFFFFu;
static const uint FADE_NUMBERS = 4096u;  // 64 x 64 pixels

ByteAddressBuffer rays : register(t8);
RWStructuredBuffer<Decoded> answers : register(u0, space1);

[numthreads(1, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const Ray ray = rays.Load<Ray>(id.x * 32u);
  Decoded answer = (Decoded)0;
  SCENE_QUERY(RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  RayDesc desc;
  desc.Origin = ray.origin;
  desc.TMin = 0.f;
  desc.Direction = ray.direction;
  desc.TMax = ray.reach;
  query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFFu, desc);
  query.Proceed();
  for (uint number = 0u; number < FADE_NUMBERS; ++number) {
    fade_pixel = uint2(number & 63u, number >> 6u);
    SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) tested;
    tested.TraceRayInline(scene, RAY_FLAG_NONE, 0xFFu, desc);
    while (tested.Proceed()) {
      answer.state |= DECODED_ASKED;
      if (CANDIDATE_PASSES(tested)) tested.CommitNonOpaqueTriangleHit();
    }
    answer.met_numbers += (tested.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? 1u : 0u;
  }
  if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    answer.state |= DECODED_MET;
    const SurfacePoint surface_point = HitSurfacePoint(query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(),
                                                       query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(), ray.direction);
    PathCone cone = (PathCone)0;
    cone.angle = (ray.last_scene > 1u) ? asfloat(ray.last_scene) : 1e-5f;  // 1e-5: every texture's finest mip
    ConeReaches(query.CommittedRayT(), cone);
    pt_asks_last = ray.last_scene == 1u;
    const HitMaterial material = READ_HIT_MATERIAL(query, surface_point, ray.direction, cone);
    pt_asks_last = false;
    if (material.there) {
      HitEntry entry;
      HitSurface surface;
      uint triangle_place;
      ReadHitEntry(query.CommittedInstanceIndex(), query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(), entry, surface,
                   triangle_place);
      const HitMaterialRecord record = hit_materials[surface.material];
      answer.state |= DECODED_THERE;
      answer.form = record.form;
      for (uint map = 0u; map < MATERIAL_MAPS; ++map) {
        const uint id_there = record.textures[map] & MATERIAL_TEXTURE_NUMBER;
        if (id_there != 0u && (id_there == MATERIAL_TEXTURE_NUMBER || hit_texture_table[id_there].mips == 0u)) answer.state |= DECODED_MISSING;
      }
      static const uint MAPS_SHOWN[4] = {MATERIAL_MAP_DIFFUSE, MATERIAL_MAP_NORMAL, MATERIAL_MAP_DECAL_DIFFUSES, MATERIAL_MAP_DECAL_NORMALS};
      for (uint shown = 0u; shown < 4u; ++shown) {
        const uint id_shown = MaterialTexture(record.textures[MAPS_SHOWN[shown]], shown < 2u ? 0.f : 2.f);
        answer.finest[shown] = (IS_HIT_TEXTURE(id_shown) && hit_texture_table[id_shown].mips != 0u) ? hit_texture_table[id_shown].first_mip : NO_MIP;
      }
      answer.colour = hit_decoded.colour;
      answer.alpha = hit_decoded.alpha;
      answer.normal = hit_decoded.normal;
      answer.gloss = hit_decoded.gloss;
      answer.specular = hit_decoded.specular;
      answer.reflectance = hit_decoded.reflectance;
      answer.f0 = MaterialF0(record.form, hit_decoded);
      answer.cut_off = MaterialCutOff(record.form);
      answer.base = material.surface.base_colour;
      answer.metalness = material.surface.metalness;
      answer.surface_f0 = material.surface.f0;
      answer.roughness = material.surface.roughness;
      answer.face = material.normals.face;
      answer.shading = material.normals.shading;
      answer.opacity = material.opacity;
    }
  }
  answers[id.x] = answer;
}
