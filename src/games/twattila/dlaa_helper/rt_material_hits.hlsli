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
  float ShroudSight(float2 uv);
  uint Texture(uint map, float slice);
};

// Whether a texture's number (MaterialTexture) is one of the table's.
#define IS_HIT_TEXTURE(id) ((id) != 0u && (id) != MATERIAL_TEXTURE_NUMBER)

#include "./rt_material.hlsli"
#include "./rt_hit_materials.hlsli"

StructuredBuffer<HitSurface> hit_surfaces : register(t2, space5);
Texture2DArray<float4> hit_ground_sums[3] : register(t9, space5);  // rt_terrain_bake.hpp's, a slice a level
StructuredBuffer<uint4> hit_ground : register(t12, space5);        // GROUND_*

// What rt_terrain_join.hlsli reads, at a hit: the game's own textures through the hits' table, its constants as the add-on copied them.
#define TERRAIN_INPUTS GroundInputs
struct GroundInputs {
  uint unused;
  float4 Constant(uint buffer, uint index);
  float4 Sample(uint map, float3 place, float level);
  float4 Load(uint map, uint2 texel);
  float2 Size(uint map);
  float4 SampleSum(uint sum, float3 place);
  float4 Level(uint level);
  float ShroudSight(float2 uv);
};
#include "./rt_terrain_join.hlsli"

// A map that the join asked for is bound in the game, but not on the card (yet): the hit has no material then.
static bool ground_map_missing = false;

uint GroundMap(uint map) { return hit_ground[GROUND_MAPS + (map >> 2u)][map & 3u]; }

// Past a buffer's end: 0, as D3D reads it.
float4 GroundInputs::Constant(uint buffer, uint index) {
  static const uint REGISTERS[8] = {GROUND_CONSTANTS_CAMERA, GROUND_CONSTANTS_WEATHER, GROUND_CONSTANTS_HEIGHT, GROUND_CONSTANTS_SURFACE,
                                    GROUND_CONSTANTS_ARRAY, GROUND_CONSTANTS_MAPPING, GROUND_CONSTANTS_GLOBAL, GROUND_CONSTANTS_SHROUD};
  uint first = GROUND_CONSTANTS;
  for (uint before = 0u; before < buffer; ++before) first += REGISTERS[before];
  return (index < REGISTERS[buffer]) ? asfloat(hit_ground[first + index]) : 0.f;
}

// Not counted: the add-on asks for every mip of the ground's maps (DEFINE_EVERY_MIP), as dxvk-remix does for the textures of its terrain baker
// [NV: dxvk-remix a437ee8 rtx_terrain_baker.cpp:144-147, rtx_texture_manager.cpp:909-929].
float4 GroundInputs::Sample(uint map, float3 place, float level) {
  const uint id = MaterialTexture(GroundMap(map), place.z);
  uint descriptor = 0u;  // whole before the read, as in ReadHitPoint: dxc carried unset ones around the paths' loop, 550 numbers in ReSTIR PT's time pass
  float2 size = 0.f;
  uint mips = 0u;
  float own_level = 0.f;
  bool held = false;
  if (IS_HIT_TEXTURE(id)) held = HeldHitTexture(id, descriptor, size, mips, own_level);
  if (!held) {
    ground_map_missing = ground_map_missing || id != 0u;
    return 0.f;
  }
  const float unit_level = level - (0.5f * log2(size.x * size.y));
  return hit_texture_views[NonUniformResourceIndex(descriptor)].SampleLevel(alpha_sampler, place.xy,
                                                                            max(own_level + MaterialLimitLevel(unit_level, size, mips), 0.f));
}

float4 GroundInputs::Load(uint map, uint2 texel) {
  const uint id = MaterialTexture(GroundMap(map), 0.f);
  const HitTextureEntry entry = hit_texture_table[IS_HIT_TEXTURE(id) ? id : HIT_TEXTURE_NONE];
  if (entry.mips == 0u || entry.first_mip != 0u) {
    ground_map_missing = ground_map_missing || id != 0u;
    return 0.f;
  }
  return hit_texture_views[NonUniformResourceIndex(entry.descriptor)].Load(int3(texel, 0));
}

float2 GroundInputs::Size(uint map) {
  const uint id = MaterialTexture(GroundMap(map), 0.f);
  const uint size = hit_texture_table[IS_HIT_TEXTURE(id) ? id : HIT_TEXTURE_NONE].size;
  return max(float2(size & 0xFFFFu, size >> 16u), 1.f);
}

float4 GroundInputs::SampleSum(uint sum, float3 place) {
  if (sum == 0u) return hit_ground_sums[0].SampleLevel(mask_clamp, place, 0.f);
  if (sum == 1u) return hit_ground_sums[1].SampleLevel(mask_clamp, place, 0.f);
  return hit_ground_sums[2].SampleLevel(mask_clamp, place, 0.f);
}

float4 GroundInputs::Level(uint level) { return asfloat(hit_ground[GROUND_LEVELS + level]); }

// The campaign's fog of war at a hit (rt_shroud.hlsli): clamped, where the join's other maps wrap. In sight until the card has the map.
float HitShroud(float2 uv) {
  const uint id = MaterialTexture(GroundMap(TERRAIN_MAP_SHROUD), 0.f);
  uint descriptor;
  float2 size;
  uint mips;
  float own_level;
  bool held = false;
  if (IS_HIT_TEXTURE(id)) held = HeldHitTexture(id, descriptor, size, mips, own_level);
  return held ? hit_texture_views[NonUniformResourceIndex(descriptor)].SampleLevel(mask_clamp, uv, 0.f).x : 1.f;
}
float GroundInputs::ShroudSight(float2 uv) { return HitShroud(uv); }
float HitInputs::ShroudSight(float2 uv) { return HitShroud(uv); }

// `map`'s texture at an array's slice: its number, 0 (the game binds none) or MATERIAL_TEXTURE_NUMBER (the card has no copy).
uint HitInputs::Texture(uint map, float slice) { return MaterialTexture(hit_materials[material].textures[map], slice); }

float4 HitInputs::BlendScale(uint index) { return (blend != 0u) ? hit_blends[blend - 1u].scales[index] : 0.f; }
float4 HitInputs::BlendConstant(uint index) { return (blend != 0u) ? hit_blends[blend - 1u].constants[index] : 0.f; }

#if defined(PATH_FIRES)
static float hit_counted_level = -1e30f;  // the level that a hit's textures are counted at, where it reads finer ones (ReadHitMaterial)
#endif
float4 HitInputs::Sample(uint map, float3 place, float unit_level) {
  const uint id = Texture(map, place.z);
  uint descriptor = 0u;  // whole before the read, as in GroundInputs::Sample
  float2 size = 0.f;
  uint mips = 0u;
  float own_level = 0.f;
  bool held = false;
  if (IS_HIT_TEXTURE(id)) held = HeldHitTexture(id, descriptor, size, mips, own_level);
  if (!held) return MaterialMissing(map, id != 0u, stand_in);
  // A decal's slice has a texture of its own, and the add-on relates the first alone to the colour texture ReadHitMaterial counts. The maps at
  // the second UV (the second colour map, tiled dirt's clean mask) lie at another level than the colour texture's; the detail map, whose
  // number the second colour map shares, is counted with them.
#if defined(PATH_FIRES)
  if (map == MATERIAL_MAP_DECAL_DIFFUSES || map == MATERIAL_MAP_SECOND_COLOUR || map == MATERIAL_MAP_ALPHA_MASK || map == MATERIAL_MAP_DECAL_NORMALS) CountHitTexture(id, max(unit_level, hit_counted_level));
#else
  if (map == MATERIAL_MAP_DECAL_DIFFUSES || map == MATERIAL_MAP_SECOND_COLOUR || map == MATERIAL_MAP_ALPHA_MASK || map == MATERIAL_MAP_DECAL_NORMALS) CountHitTexture(id, unit_level);
#endif
  const uint word = hit_materials[material].textures[map];
  const float level = max(own_level + MaterialLimitLevel(unit_level, size, mips), 0.f);
  const Texture2D<float4> view = hit_texture_views[NonUniformResourceIndex(descriptor)];
#if defined(OPACITY_MICROMAPS)
  // The game's own sampler by its number, one read for all of them, as a mask's (rt_scene.hlsli AlphaPasses) [NV: RTX Remix a437ee8
  // common_bindings.slangh:57, opaque_surface_material_interaction.slangh:324; falcor2 897e642 texture_manager.slang:118-124].
  const SamplerState own = SamplerDescriptorHeap[NonUniformResourceIndex(MaterialSampler(word))];
  return view.SampleLevel(own, place.xy, level);
#else
  const uint2 address = uint2(word >> MATERIAL_ADDRESS_SHIFT, word >> (MATERIAL_ADDRESS_SHIFT + 2u)) & 3u;
  float2 uv = place.xy;
  float4 texel;
  SAMPLE_ADDRESSED(texel, view, address, uv, level)
  return texel;
#endif
}

#if defined(HIT_DECODED)
static MaterialDecoded hit_decoded;  // rt_hit_decoded.hlsl reads it
#endif

// The game's diffuse scale: 0.004 with its HDR on, else 1; 0 is not known yet.
float FireDiffuseScale() {
  const float scale = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;
  return (scale > 0.f) ? scale : 1.f;
}

struct HitMaterial {
  bool there;  // false: a surface that has none (water, soldiers and animals, flat soldiers' cards, swaying plants, what the add-on could not send, ground without its join): HitColour's colour, the triangle's normal
  bool from_cell;  // HitAlbedo's cell was asked, for its colour or a texture's stand-in: SHaRC's update keeps that cell (rt_sharc_update.hlsli)
  uint kind;   // MATERIAL_KIND_*
  float alpha;
  float opacity;  // MaterialDecoded's where the kind is a leaf's (SlotOf)
  float fade;
  MaterialSurface surface;
  MaterialNormals normals;
#if defined(PATH_FIRES)
  float glow;             // FireWeight here, 0: it does not burn, or a map that it reads is not on the card
  uint3 fire_lights;      // HitEntry::lights
  uint fire_triangle;     // its place in hit_corners
#endif
#if defined(SEE_THROUGH)
  bool layer_known;  // a leaf or a blade whose colour texture is on the card
  float layer_alpha;  // MaterialDecoded's
  float layer_left;
  float layer_edge;  // under 0: a blade that the ray's start sees edge-on, which the game leaves out of its picture
#endif
};
#if defined(SEE_THROUGH)
static bool layers_asked = false;  // the hit is one of the see-through things' own scene (rt_see_through.hlsl)
#endif

// The scene a path asks (rt_scene.hlsli SCENE_RECORD): its frame, a record's word, and of what moves an instance's entry. The rest of last
// frame's still stands where it was (HitMaterialData). Macros, so that every other build keeps its bytes.
#if defined(PT_LAST_SCENE_BUILD)
ByteAddressBuffer hit_last : register(t27, space5);
HitFrame SceneHitFrame() {
#if !defined(MUTANT_LAST_ENTRIES_TODAY)  // tests only: last frame's hits find today's entries
  if (pt_asks_last) return hit_last.Load<HitFrame>(0u);
#endif
  return hit_frame[0];
}
uint2 SceneHitWord(uint record_index) {
  if (pt_asks_last) return hit_last.Load2(HIT_LAST_WORDS + (record_index * 8u));
  return hit_words[record_index];
}
HitEntry SceneMovingEntry(uint at) {
  if (pt_asks_last) return hit_last.Load<HitEntry>(HIT_LAST_ENTRIES + ((at - hit_last.Load(HIT_LAST_MOVING_FIRST)) * HIT_LAST_ENTRY_BYTES));
  return hit_entries[at];
}
#define SCENE_HIT_FRAME SceneHitFrame()
#define SCENE_HIT_WORD(index) SceneHitWord(index)
#define SCENE_MOVING_ENTRY(at) SceneMovingEntry(at)
#else
#define SCENE_HIT_FRAME hit_frame[0]
#define SCENE_HIT_WORD(index) hit_words[index]
#define SCENE_MOVING_ENTRY(at) hit_entries[at]
#endif

#if !defined(WATER_WAY_ALONE)  // a pass whose rays read the water's numbers and no material (rt_di_shade.hlsl) needs nothing below
// The entry of the thing that was hit and its surface (entry.surface 0: none), and its triangle: a still mesh's in hit_corners; of what is
// captured as drawn, whose surface has instance_corners, its first corner in hit_moving_values. Of a rope: the first of the drawn ribbon's two
// triangles at that piece, whose four strips' triangles are here (rt_rope_strips.hlsl).
void ReadHitEntry(uint instance_index, uint record_index, uint primitive, out HitEntry entry, out HitSurface surface, out uint triangle_place) {
  entry = (HitEntry)0;
  surface = (HitSurface)0;
  triangle_place = 0u;
  const uint4 record = SCENE_RECORD(record_index);
  [branch] if (((record.z >> 16) & RECORD_ENTRY) != 0u) {
    // Its record may be a cluster's, which starts anywhere in the draw: the vertex says the corner.
    const uint2 word = SCENE_HIT_WORD(record_index);
    surface = hit_surfaces[word.x];
    const uint drawn = IsRope(record_index) ? (primitive >> 2) * 2u : primitive;
    const uint corner = (SCENE_FIRST_PLACE(record_index) & CORNER_IN_PIECE) - (surface.first_vertex & CORNER_IN_PIECE)
                        + drawn * 3u;
    entry = SCENE_MOVING_ENTRY(word.y + corner / max(surface.instance_corners, 1u));
    triangle_place = surface.first_value + corner;
  } else {
    const uint first = SCENE_HIT_FRAME.entries_first;  // the layers' records all say where their entries are
    [branch] if (first != HIT_NO_ENTRIES) {
      const uint at = first + instance_index;
      entry = hit_entries[at];
      triangle_place = record.y + primitive;
      if (entry.surface == HIT_SURFACE_BESIDE) {
        surface = hit_own_surfaces[at];
      } else if (entry.surface != 0u) {
        surface = hit_surfaces[entry.surface];
      }
    }
  }
}

// The hit's place on the mesh. The corners' words lie as the mesh's layout says, whatever the material (the floor lies on any).
MaterialPoint ReadHitPoint(HitEntry entry, HitSurface surface, uint triangle_place, uint words_kind, float2 barycentrics, float3x3 object_to_world, float3 place, out MaterialWords words) {
  HitCorners corners = (HitCorners)0;
  [branch] if (surface.instance_corners != 0u) {
    for (uint corner = 0u; corner < 3u; ++corner) {
#if defined(SEE_THROUGH)
      HitCorner values;
      if (layers_asked) {
        values = layer_values[triangle_place + corner];
      } else {
        values = hit_moving_values[triangle_place + corner];
      }
#else
      const HitCorner values = hit_moving_values[triangle_place + corner];
#endif
      corners.words[2u * corner] = values.low;
      corners.words[(2u * corner) + 1u] = values.high;
    }
  } else {
    corners = hit_corners[triangle_place];
  }
  uint i;
  HIT_CORNER_WORDS(words, i, corners, entry, object_to_world)
  return MaterialUnpack(words_kind, words, float3(1.f - barycentrics.x - barycentrics.y, barycentrics), place);
}

// `normal`, a MaterialPoint's, as the thing is placed. The game leaves a campaign tree's as the mesh has it and lights with that
// (rt_capture_campaign_tree.vs_4_0.hlsl): here by the rows that place its shape [NV: RTXDI FullSample SceneGeometry.hlsli:115].
float3 PlacedNormal(uint words_kind, HitEntry entry, float3 normal) {
  if (words_kind == MATERIAL_KIND_CAMPAIGN_TREE) {
    normal = mul(float3x3(asfloat(entry.instance[0].xyz), asfloat(entry.instance[1].xyz), asfloat(entry.instance[2].xyz)), normal);
  }
  return normal;
}

// A surface without a material of the game's.
void TakeHitColour(SurfacePoint surface_point, inout HitMaterial result) {
  result.surface.base_colour = HitColour(surface_point.position, surface_point.face_normal);
  result.surface.diffuse = result.surface.base_colour;
  result.surface.roughness = 1.f;
  result.from_cell = true;
}

// Of a trace's hit: its `query` (SurfaceHit or RayQuery) committed it, `surface_point` is HitSurfacePoint's there, `ray` the direction it
// was met from, `cone` the path's there (ConeReaches).
#define READ_HIT_MATERIAL(query, surface_point, ray, cone)                                                                              \
  ReadHitMaterial((query).CommittedInstanceIndex(), (query).CommittedInstanceID() + (query).CommittedGeometryIndex(),                     \
                  (query).CommittedPrimitiveIndex(), (query).CommittedTriangleBarycentrics(), (float3x3)(query).CommittedObjectToWorld3x4(), \
                  (surface_point), (ray), (cone).width, (query).CommittedRayT(), HIT_CARD(query) != NO_CARD)

#if defined(HIT_MATERIAL_ROOM)
#include HIT_MATERIAL_ROOM  // tests only: `bool RoomMaterial(float3 place, float3 face, out HitMaterial)`, a room's materials without the game's files
#endif

HitMaterial ReadHitMaterial(uint instance_index, uint record_index, uint primitive, float2 barycentrics, float3x3 object_to_world, SurfacePoint surface_point,
                            float3 ray, float cone_width, float ray_length, bool card) {
  HitMaterial result = (HitMaterial)0;
  result.normals.face = surface_point.face_normal;
  result.normals.shading = surface_point.face_normal;
  result.fade = 1.f;
  result.alpha = 1.f;
  result.opacity = 1.f;
  const HitFrame frame = SCENE_HIT_FRAME;
  // The cache's training reads a level coarser [NV: RTXPT Rtxpt\Sharc\SharcIntegration.h:59].
  const float bias = CACHE_PATH ? (frame.level_bias + 1.f) : frame.level_bias;
  const float3 place = GlobalPlace(surface_point.position);
#if defined(HIT_MATERIAL_ROOM)
  HitMaterial room;
  if (RoomMaterial(place, surface_point.face_normal, room)) return room;
#endif
  // `card`: a flat soldier's box, which stands behind the scene's own instances: at its place in the list is nobody's entry. As a surface without
  // a material; what the sprite's own picture shows is no material of the game's.
  [branch] if (card) {
    TakeHitColour(surface_point, result);
    return result;
  }

  // The ground, by its record's mark: it has no surface, its material is the game's own join of the sums drawn from above [NV: dxvk-remix
  // a437ee8 rtx_terrain_baker.cpp:276-560], the bed of the sea its own texture. Without the game's join in this frame, or with a map that
  // is not on the card: a surface without a material, as below. A rock has a surface, whose three targets add to those sums before the join.
  const uint record_flags = SCENE_RECORD(record_index).z >> 16;
  const uint2 ground = hit_ground[GROUND_FRAME].xy;
  const bool on_ground = ground.x != 0u && (record_flags & (RECORD_MASKED | RECORD_GROUND)) == RECORD_GROUND;
  TerrainSums rock = (TerrainSums)0;
  uint rock_blends = 0u;
  HitEntry entry = (HitEntry)0;
  HitSurface surface = (HitSurface)0;
  uint triangle_place = 0u;
  [branch] if (!on_ground) ReadHitEntry(instance_index, record_index, primitive, entry, surface, triangle_place);
  // A rock with a depth draw and no material draw, as far out on the campaign map: the game's join colours it as ground.
  const bool bare_rock = surface.layout == 0u && surface.rock_blends == TERRAIN_BLENDS_UNKNOWN && ground.x != 0u;
  const bool ground_alone = on_ground || bare_rock;
  // The side that is its front: the ground's upper one; of a rock, a closed body, the side that a ray meets, also where it overhangs.
  float3 front = (on_ground && surface_point.face_normal.y < 0.f) ? -surface_point.face_normal : surface_point.face_normal;
  [branch] if (!ground_alone) {
    const uint form = hit_materials[surface.material].form;
    const uint kind = form & MATERIAL_KIND;
    // Asked before the decode: form 0 decodes too, it is the floor's. rt_material_inputs.hpp Layout NONE: decals and particles; grass
    // without its instance's words has no size to take out of its normal; a rock without the game's join in this frame.
    result.there = entry.surface != 0u && surface.layout != 0u && surface.layout < HIT_LAYOUTS
                   && (kind != MATERIAL_KIND_GRASS || asfloat(entry.instance[0].y) != 0.f) && (kind != MATERIAL_KIND_ROCK || ground.x != 0u);
    [branch] if (!result.there) {
      TakeHitColour(surface_point, result);
      return result;
    }
    result.kind = kind;
    // No colour and no values of its corners: what it mirrors and takes stands in its surface's constants.
    [branch] if (kind == MATERIAL_KIND_WATER) return result;

    const uint words_kind = HIT_LAYOUT_KINDS[surface.layout];
    MaterialWords words;
    const bool rope = IsRope(record_index);
    float2 weights = barycentrics;
    if (rope) {
      // In the ribbon's first triangle (its corners: the pair at the piece's start, one at its end), in the middle of the ribbon.
      const float share = ((primitive & 1u) == 0u) ? barycentrics.x + barycentrics.y : barycentrics.y;
      weights = float2(0.5f - 0.5f * share, share);
    }
    MaterialPoint hit = ReadHitPoint(entry, surface, triangle_place, words_kind, weights, object_to_world, place, words);
    if (rope) {
      // The ribbon as if it were turned to this ray: the place across it comes from the round normal, which the decode then makes again out of it
      // [NV: RTX Remix a437ee8 resolve.slangh:1027-1038]. The rope's way is its strips' [NV: RTXCR samples/pathtracer/shaders/morphTargetAnimation.cs.hlsl:200-208,
      // the frame out of the moved piece]: the game's word has it as the ship's mesh does, not turned with the ship (3926A823), and only tells which of
      // the two ways it is, so that `across` points to the side at which the picture has its right edge.
      float4 start;
      float4 end;
      RopePiece(record_index, primitive, start, end);
      const float3 way = normalize(mul(object_to_world, end.xyz - start.xyz));
      hit.along = (dot(hit.along, way) < 0.f) ? -way : way;
      const float3 side = cross(ray, hit.along);
      // A ray exactly along the rope has no side of its own: the round body's then.
      hit.across = normalize((dot(side, side) > 1e-12f) ? side : cross(surface_point.face_normal, hit.along));
      hit.normal = normalize(cross(hit.across, hit.along));
      if (dot(hit.normal, ray) > 0.f) hit.normal = -hit.normal;
      hit.uv.x = 0.5f + 0.5f * dot(surface_point.face_normal, hit.across);
    }

    // One level for all textures of the material, by the cone against the flat triangle.
    float3 positions_there[3];
    TriangleCorners(record_index, primitive, positions_there[0], positions_there[1], positions_there[2]);
    const bool halves = words_kind == MATERIAL_KIND_BRANCH || words_kind == MATERIAL_KIND_LEAF;
    float4 uvs[3] = (float4[3])0;  // whole before its loop, as in ReadHitPoint
    uint i;
    for (i = 0u; i < 3u; ++i) uvs[i] = halves ? float4(MaterialHalves(words.low[i].x), MaterialHalves(words.high[i].w)) : asfloat(words.low[i]);
    const float3 edges[2] = {mul(object_to_world, positions_there[1] - positions_there[0]), mul(object_to_world, positions_there[2] - positions_there[0])};
    const float2 first_uvs[2] = {uvs[1].xy - uvs[0].xy, uvs[2].xy - uvs[0].xy};
    const float2 second_uvs[2] = {uvs[1].zw - uvs[0].zw, uvs[2].zw - uvs[0].zw};
    const float2 grounds[2] = {edges[0].xz, edges[1].xz};
    hit.level = MaterialUnitLevel(cone_width, ray, surface_point.face_normal, edges, first_uvs, bias);
    if ((form & (MATERIAL_TILED_DIRT | MATERIAL_SECOND_COLOUR)) != 0u) hit.second_level = MaterialUnitLevel(cone_width, ray, surface_point.face_normal, edges, second_uvs, bias);
    hit.world_level = MaterialUnitLevel(cone_width, ray, surface_point.face_normal, edges, grounds, bias);
    // A leaf's thickness is read where the lobe's author reads it: 16 pixels wide at the last ray's length, without the cone's scatter and
    // the upscaler's bias [NV: dx12_forest_ray_tracing 86e32b7 shaders/renderer/raytrace_utils.h:52-58]. At the cone's own level, mostly the
    // 16 x 16 mip after a bounce, a leaf and the holes round it are one alpha, and a third more light would pass. [OURS OP-640: a read beside the
    // colour's, hers is one; the slope, the size and the last mip are MaterialUnitLevel's and MaterialLimitLevel's, .02 off hers in the mean.]
    // Not counted: a cut-out's colour map is held whole (rt_material_table.hpp, DEFINE_KEEP_TOP), a finer count would only load its other maps.
    hit.leaf_level = hit.level;
    if (MaterialIsLeaf(kind)) hit.leaf_level = MaterialUnitLevel(16.f * CameraCone().angle * ray_length, ray, surface_point.face_normal, edges, first_uvs, 0.f);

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
    bool has_own_colour = true;
    for (i = 0u; i < 3u; ++i) {
      const uint id = inputs.Texture(STANDS_IN[i], 0.f);
      missing = missing || (id != 0u && (id == MATERIAL_TEXTURE_NUMBER || hit_texture_table[id].mips == 0u));
      if (i == 0u) has_own_colour = !missing;
    }
    [branch] if (missing) {
      inputs.stand_in = HitAlbedo(surface_point.position, surface_point.face_normal);
      result.from_cell = true;
    }

    MaterialFrame now;
    now.camera = frame.camera;
    now.time = frame.time;
    now.wind = frame.wind;
    now.snow = frame.snow;
    now.rain = frame.weather == 1u;
    now.rain_gloss = frame.rain_gloss;
    now.rain_specular = frame.rain_specular;
    now.grass_fade = frame.grass_fade;
    // By the join's numbers: without one in this frame they are an older frame's. HitAlbedo's colour is the picture's, with the fog of war in it.
    now.shroud = (Shroud)0;
    if ((form & MATERIAL_SHROUD) != 0u && ground.x != 0u && has_own_colour) now.shroud = ReadShroud((GroundInputs)0);
#if defined(PATH_FIRES)
    // A burning surface that gives light is read at the finest level the card holds, as its mean in the list was (rt_fire_inputs.hlsli
    // FireGlowAt). [OURS OP-047: RTXPT reads a hit at its cone's level (PathTracerBridgeDonut.hlsli:68-82); its emission is one map, this glow a
    // formula over three, whose value of the maps' means is .47 to 1.44 of its true mean.] The textures are still counted at the cone's.
    // CONTROL_FIRE_CONE_LEVEL (tests): at the cone's.
    float burn;
    const bool burns = neeat_fires && entry.lights.x != 0u && MaterialFire(form, entry.instance, burn) != FIRE_NONE && !missing
                       && IS_HIT_TEXTURE(inputs.Texture(MATERIAL_MAP_FIRE, 0.f)) && hit_texture_table[inputs.Texture(MATERIAL_MAP_FIRE, 0.f)].mips != 0u;
    if (burns) {
      result.fire_lights = entry.lights;
      result.fire_triangle = triangle_place;
#if !defined(CONTROL_FIRE_CONE_LEVEL)
      hit_counted_level = ((form & (MATERIAL_TILED_DIRT | MATERIAL_SECOND_COLOUR)) != 0u) ? min(hit.level, hit.second_level) : hit.level;
      hit.level = MATERIAL_FINEST;
      hit.second_level = MATERIAL_FINEST;
      hit.world_level = MATERIAL_FINEST;
      hit.leaf_level = MATERIAL_FINEST;
#endif
    }
#endif
    const MaterialDecoded decoded = MaterialDecode(inputs, form, HitMaterialDraw(surface, form), now, hit);
#if defined(PATH_FIRES)
    if (burns) result.glow = FireWeight(decoded.fire_form, decoded.fire);
    hit_counted_level = -1e30f;
#endif
#if defined(HIT_DECODED)
    hit_decoded = decoded;
#endif
    [branch] if (kind != MATERIAL_KIND_ROCK) {
      result.alpha = decoded.alpha;
      result.opacity = decoded.opacity;
      result.fade = decoded.fade;
#if defined(SEE_THROUGH)
      result.layer_known = MaterialIsLeaf(kind) && IS_HIT_TEXTURE(colour_id) && has_own_colour;
      result.layer_alpha = decoded.layer_alpha;
      result.layer_left = decoded.layer_left;
      if (kind == MATERIAL_KIND_GRASS) result.layer_edge = MaterialBladeLeft(inputs, hit, surface_point.face_normal, ray);
#endif
      result.surface = MaterialSurfaceOf(form, decoded);
      result.normals = MaterialTurnNormals(surface_point.face_normal, PlacedNormal(words_kind, entry, hit.normal), decoded.normal, ray);
      return result;
    }
    // What the game's writer (17F0F5DC, The Dawnless Days' 41741DC5) puts into the sums: ten times its reflectance as the weight, which its
    // normal does not have.
    const float weight = 10.f * decoded.reflectance;
    rock.colour = float4(weight * decoded.colour, weight);
    rock.normal = float4(decoded.normal, weight);
    rock_blends = surface.rock_blends;
    front = hit.normal;
  }

  const GroundInputs ground_inputs = (GroundInputs)0;
  TerrainHit ground_hit;
  ground_hit.world = place;
  // MaterialUnitLevel's, in metres of the map: the ground's textures lie over x and z, so a triangle's area in them is |y| of its normal
  // times its own [NV: RTXPT TexLODHelpers.hlsli:114-160].
  ground_hit.footprint = abs(cone_width) * exp2(bias) * sqrt(abs(surface_point.face_normal.y) / max(abs(dot(ray, surface_point.face_normal)), 1e-6f));
  ground_map_missing = false;
  bool joined = true;
  TerrainMaterial terrain = (TerrainMaterial)0;
  [branch] if (on_ground && (record_flags & RECORD_SEA_FLOOR) != 0u) {
    joined = ReadTerrainSeaFloor(ground_inputs, ground_hit, terrain);
  } else {
    TerrainSums sums = AddTerrainGlobalLayer(ground_inputs, ground_hit, ground.y, ReadTerrainSums(ground_inputs, place.xz));
    if (!ground_alone) sums = AddTerrainTargets(sums, rock, rock_blends);
    terrain = JoinTerrain(ground_inputs, ground.x - 1u, sums, ground_hit);
  }
  result.there = joined && !ground_map_missing;
  [branch] if (!result.there) {
    TakeHitColour(surface_point, result);
    return result;
  }
  result.surface = MaterialConvert(terrain.colour, 1.f - terrain.reflectance, terrain.reflectance * terrain.specular, terrain.gloss);
  result.normals = MaterialTurnNormals(surface_point.face_normal, front, terrain.normal, ray);
#if defined(HIT_DECODED)
  hit_decoded = (MaterialDecoded)0;
  hit_decoded.colour = terrain.colour;
  hit_decoded.alpha = 1.f;
  hit_decoded.normal = terrain.normal;
  hit_decoded.gloss = terrain.gloss;
  hit_decoded.specular = terrain.specular;
  hit_decoded.reflectance = terrain.reflectance;
  hit_decoded.fade = 1.f;
#endif
  return result;
}

#include "./rt_material_slot.hlsli"

// The unified path tracer's hits: the shading normal bent until a mirror's ray stays above the triangle, once, before anything takes it, or
// metal with a normal map would be black where it is seen flat [NV: RTXDI FullSample PathTracer\RAB_PathTracer.hlsli:238, :255, at every hit].
void BendHitNormal(inout HitMaterial material, float3 view) {
#if !defined(MUTANT_SLOT_NOT_BENT)
  if (slot_unified && material.there) material.normals.shading = LobeNormal(material.normals.shading, material.normals.face, view);
#endif
}

// What the hit answers light with; `view`: toward where the ray came from. A thin record is a sheet, whatever its kind: flags are among the
// rigid ones, and the shadow rays let light through by that bit (SurfaceTransmittance). Attila's branches and trunks are solid: nothing
// cuts them out (rt_core.hpp), and as leaves they would glow. A hit without a material keeps the light it had: its colour plain, its record's
// share through it.
MaterialSlot SlotOf(HitMaterial material, uint record_flags, float3 view) {
  uint kind = SLOT_SOLID;
  float through = 0.f;
  if (!material.there) {
    through = SurfaceTransmittance(record_flags);
#if defined(MUTANT_SLOT_SHEET_BY_KIND)
  } else if (material.kind == MATERIAL_KIND_CLOTH || material.kind == MATERIAL_KIND_SAIL) {  // tests only
#else
  } else if ((record_flags & RECORD_THIN) != 0u) {
#endif
    through = THIN_TRANSMITTANCE;
  } else if (MaterialIsLeaf(material.kind)
#if defined(MUTANT_SLOT_BRANCH_LEAF)
             || material.kind == MATERIAL_KIND_BRANCH  // tests only
#endif
  ) {
    kind = SLOT_LEAF;
  }
  if (through > 0.f) kind = SLOT_SHEET;
#if defined(MUTANT_SLOT_BASE_WHOLE)
  const bool matte_alone = false;  // tests only: the base colour whole beside the shine
#else
  const bool matte_alone = slot_unified && material.there;  // the metal's part is the shine's
#endif
  return MakeSlot(kind, !material.there, matte_alone ? material.surface.diffuse : material.surface.base_colour, material.surface.f0, material.surface.roughness,
                  material.opacity, through, SCENE_HIT_FRAME.leaf_light, material.normals, view);
}
#endif  // !WATER_WAY_ALONE

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_HITS_HLSLI_
