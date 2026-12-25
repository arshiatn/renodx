/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's material where a path's ray met a surface (R-2386): the hit's place in the TLAS finds its entry, surface, material and
// corners (rt_hit_materials.hlsli), rt_material.hlsli decodes them [NV: RTXPT 303b408 Shaders\IntroSample\FastHitShaders.hlsl:43-49,
// PathTracer\PathTracerSurfaceBridgeDonut.hlsli:303-371]. rt_path.hlsli includes it behind HitColour, in the builds with RT_HIT_MATERIALS alone.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_HITS_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_HITS_HLSLI_

#define MATERIAL_INPUTS HitInputs

struct HitInputs {
  uint material;    // in hit_materials
  uint blend;       // HitSurface::blend
  float3 stand_in;  // HitAlbedo's, where a colour texture is not on the card yet (MaterialMissing)
  float4 Sample(uint map, float3 place, float unit_level);
  float4 BlendScale(uint index);
  float4 BlendConstant(uint index);
  uint Texture(uint map, float slice);
};

// Whether a texture's number (MaterialTexture) is one of the table's.
#define IS_HIT_TEXTURE(id) ((id) != 0u && (id) != MATERIAL_TEXTURE_NUMBER)

#include "./rt_material.hlsli"
#include "./rt_hit_materials.hlsli"

StructuredBuffer<HitSurface> hit_surfaces : register(t2, space5);

// `map`'s texture at an array's slice: its number, 0 (the game binds none) or MATERIAL_TEXTURE_NUMBER (the card has no copy).
uint HitInputs::Texture(uint map, float slice) { return MaterialTexture(hit_materials[material].textures[map], slice); }

float4 HitInputs::BlendScale(uint index) { return (blend != 0u) ? hit_blends[blend - 1u].scales[index] : 0.f; }
float4 HitInputs::BlendConstant(uint index) { return (blend != 0u) ? hit_blends[blend - 1u].constants[index] : 0.f; }

float4 HitInputs::Sample(uint map, float3 place, float unit_level) {
  const uint id = Texture(map, place.z);
  uint descriptor;
  float2 size;
  uint mips;
  float own_level;
  bool held = false;
  if (IS_HIT_TEXTURE(id)) held = HeldHitTexture(id, descriptor, size, mips, own_level);
  if (!held) return MaterialMissing(map, id != 0u, stand_in);
  // A decal's slice has a texture of its own, and the add-on relates the first alone to the colour texture ReadHitMaterial counts.
  if (map == MATERIAL_MAP_DECAL_DIFFUSES || map == MATERIAL_MAP_DECAL_NORMALS) CountHitTexture(id, unit_level);
  const uint word = hit_materials[material].textures[map];
  const uint2 address = uint2(word >> MATERIAL_ADDRESS_SHIFT, word >> (MATERIAL_ADDRESS_SHIFT + 2u)) & 3u;
  const float level = max(own_level + MaterialLimitLevel(unit_level, size, mips), 0.f);
  const Texture2D<float4> view = hit_texture_views[NonUniformResourceIndex(descriptor)];
  float2 uv = place.xy;
  float4 texel;
  SAMPLE_ADDRESSED(texel, view, address, uv, level)
  return texel;
}

#if defined(HIT_DECODED)
static MaterialDecoded hit_decoded;  // rt_hit_decoded.hlsl reads it
#endif

struct HitMaterial {
  bool there;  // false: a surface that has none (water, moving things, what the add-on could not send): HitColour's colour, the triangle's normal
  uint kind;   // MATERIAL_KIND_*
  float alpha;
  float fade;
  MaterialSurface surface;
  MaterialNormals normals;
};

// Of a triangle hit: a trace's `query` (SurfaceHit or RayQuery) committed it, `surface_point` is HitSurfacePoint's there, `ray` the direction it
// was met from, `cone` the path's there (ConeReaches).
#define READ_HIT_MATERIAL(query, surface_point, ray, cone)                                                                              \
  ReadHitMaterial((query).CommittedInstanceIndex(), (query).CommittedInstanceID() + (query).CommittedGeometryIndex(),                     \
                  (query).CommittedPrimitiveIndex(), (query).CommittedTriangleBarycentrics(), (float3x3)(query).CommittedObjectToWorld3x4(), \
                  (surface_point), (ray), (cone).width)

HitMaterial ReadHitMaterial(uint instance_index, uint record_index, uint primitive, float2 barycentrics, float3x3 object_to_world, SurfacePoint surface_point,
                            float3 ray, float cone_width) {
  HitMaterial result = (HitMaterial)0;
  result.normals.face = surface_point.face_normal;
  result.normals.shading = surface_point.face_normal;
  result.fade = 1.f;
  result.alpha = 1.f;
  const HitFrame frame = hit_frame[0];
  bool traced_now = frame.entries_first != HIT_NO_ENTRIES;
#if defined(PT_LAST_SCENE_BUILD)
  // The entries are this trace's: a place in last frame's TLAS is another thing's here.
  if (pt_asks_last) traced_now = false;
#endif
  HitEntry entry = (HitEntry)0;
  HitSurface surface = (HitSurface)0;
  [branch] if (traced_now) {
    const uint at = frame.entries_first + instance_index;
    entry = hit_entries[at];
    if (entry.surface == HIT_SURFACE_BESIDE) {
      surface = hit_own_surfaces[at];
    } else if (entry.surface != 0u) {
      surface = hit_surfaces[entry.surface];
    }
  }
  const uint form = hit_materials[surface.material].form;
  const uint kind = form & MATERIAL_KIND;
  // Asked before the decode: form 0 decodes too, it is the floor's. rt_material_inputs.hpp Layout NONE: water, decals and particles; grass
  // without its instance's words has no size to take out of its normal.
  result.there = entry.surface != 0u && surface.layout != 0u && surface.layout < HIT_LAYOUTS && (kind != MATERIAL_KIND_GRASS || asfloat(entry.instance[0].y) != 0.f);
  [branch] if (!result.there) {
    result.surface.base_colour = HitColour(surface_point.position, surface_point.face_normal);
    result.surface.diffuse = result.surface.base_colour;
    result.surface.roughness = 1.f;
    return result;
  }
  result.kind = kind;

  // The corners' words lie as the mesh's layout says, whatever the material (the floor lies on any).
  const uint words_kind = HIT_LAYOUT_KINDS[surface.layout];
  const HitCorners corners = hit_corners[records[record_index].y + primitive];
  MaterialWords words = (MaterialWords)0;  // as `uvs` below whole before its loop: dxc carries an unset one around the paths' vertex loop
  uint i;
  for (i = 0u; i < 3u; ++i) {
    words.low[i] = corners.words[2u * i];
    words.high[i] = corners.words[(2u * i) + 1u];
    words.rows[i] = entry.rows[i];
  }
  words.instance = entry.instance;
  words.placement = object_to_world;
  const float3 place = GlobalPlace(surface_point.position);
  MaterialPoint hit = MaterialUnpack(words_kind, words, float3(1.f - barycentrics.x - barycentrics.y, barycentrics), place);

  // One level for all textures of the material, by the cone against the flat triangle.
  float3 positions_there[3];
  TriangleCorners(record_index, primitive, positions_there[0], positions_there[1], positions_there[2]);
  const bool halves = words_kind == MATERIAL_KIND_BRANCH || words_kind == MATERIAL_KIND_LEAF;
  float4 uvs[3] = (float4[3])0;
  for (i = 0u; i < 3u; ++i) uvs[i] = halves ? float4(MaterialHalves(words.low[i].x), MaterialHalves(words.high[i].w)) : asfloat(words.low[i]);
  const float3 edges[2] = {mul(object_to_world, positions_there[1] - positions_there[0]), mul(object_to_world, positions_there[2] - positions_there[0])};
  const float2 first_uvs[2] = {uvs[1].xy - uvs[0].xy, uvs[2].xy - uvs[0].xy};
  const float2 second_uvs[2] = {uvs[1].zw - uvs[0].zw, uvs[2].zw - uvs[0].zw};
  const float2 grounds[2] = {edges[0].xz, edges[1].xz};
#if defined(SHARC_UPDATE)
  // The cache's training reads a level coarser [NV: RTXPT Rtxpt\Sharc\SharcIntegration.h:59].
  const float bias = frame.level_bias + 1.f;
#else
  const float bias = frame.level_bias;
#endif
  hit.level = MaterialUnitLevel(cone_width, ray, surface_point.face_normal, edges, first_uvs, bias);
  if ((form & MATERIAL_TILED_DIRT) != 0u) hit.second_level = MaterialUnitLevel(cone_width, ray, surface_point.face_normal, edges, second_uvs, bias);
  hit.world_level = MaterialUnitLevel(cone_width, ray, surface_point.face_normal, edges, grounds, bias);

  HitInputs inputs;
  inputs.material = surface.material;
  inputs.blend = surface.blend;
  inputs.stand_in = 0.f;
  // The colour texture's read is counted once a hit; the add-on has related the material's others to it [NV: Remix a437ee8
  // opaque_surface_material_interaction.slangh:788, :484-497]. A blend of textures has none: its first layer that is there, as
  // rt_material_table.hpp MaterialOf relates them.
  uint colour_map = MATERIAL_MAP_DIFFUSE;
  if (kind == MATERIAL_KIND_BLEND) {
    colour_map = MATERIAL_MAP_BLEND_0;
    for (i = 0u; i < 7u && !IS_HIT_TEXTURE(inputs.Texture(colour_map, 0.f)); ++i) ++colour_map;
  }
  const uint colour_id = inputs.Texture(colour_map, 0.f);
  if (IS_HIT_TEXTURE(colour_id)) CountHitTexture(colour_id, hit.level);
  // Its stand-in is looked up only where a map that takes it is not on the card.
  static const uint STANDS_IN[3] = {MATERIAL_MAP_DIFFUSE, MATERIAL_MAP_BURNT, MATERIAL_MAP_FAR_DIFFUSE};
  bool missing = false;
  for (i = 0u; i < 3u; ++i) {
    const uint id = inputs.Texture(STANDS_IN[i], 0.f);
    missing = missing || (id != 0u && (id == MATERIAL_TEXTURE_NUMBER || hit_texture_table[id].mips == 0u));
  }
  [branch] if (missing) inputs.stand_in = HitAlbedo(surface_point.position, surface_point.face_normal);

  MaterialFrame now;
  now.camera = frame.camera;
  now.time = frame.time;
  now.wind = frame.wind;
  now.snow = frame.snow;
  now.rain = frame.weather == 1u;
  now.rain_gloss = frame.rain_gloss;
  now.rain_specular = frame.rain_specular;
  now.grass_fade = frame.grass_fade;
  const MaterialDecoded decoded = MaterialDecode(inputs, form, HitMaterialDraw(surface, form), now, hit);
#if defined(HIT_DECODED)
  hit_decoded = decoded;
#endif
  result.alpha = decoded.alpha;
  result.fade = decoded.fade;
  result.surface = MaterialSurfaceOf(form, decoded);
  result.normals = MaterialTurnNormals(surface_point.face_normal, hit.normal, decoded.normal, ray);
  return result;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_HITS_HLSLI_
