/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where the fire passes (rt_fire_lights.hlsl) read the frame: its placements, their triangles and maps, its torches. With
// RT_HIT_MATERIALS (the helper's builds) from the scene that rt_place.cs_6_5.hlsl has just written and the hits' materials; without
// it from plain buffers, which test/tw_rt_fire fills.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_INPUTS_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_INPUTS_HLSLI_

#if defined(RT_HIT_MATERIALS)
#define HIT_TEXTURES_UNCOUNTED
#include "./rt_path.hlsli"
#include "./rt_place_key.hlsli"
#endif
#include "../torch_falloff.hlsli"
#include "./rt_fire_weight.hlsli"

static const uint FIRE_NO_KEY = 0xFFFFFFFFu;

// A placement: one instance of the ray tracing scene.
struct FireSlot {
  // The TLAS instance's: from where the mesh's ray structure has its corners (a still mesh's first placement in the world) to
  // this placement in the world.
  float4 rows[3];
  // The game's own, from the mesh's space to this placement: rows x the first placement's (rt_place build_rows). The box is in
  // that space; one around the structure's corners would be the turned first placement's world box, metres too wide.
  float4 box_rows[3];
  float3 box_low;
  uint triangles;
  float3 box_high;
  uint first_corner;
  uint form;  // FIRE_NONE also for what no path ray can meet: grass, sprites, smoke
  float burn;
  uint maps;  // the scene's: the placement's own number
  uint key;  // its place in the table of kept placements; FIRE_NO_KEY: none, so no votes carry over
};

// A torch of the game's list, in the order of the light list.
struct FireTorch {
  float3 place;
  float reach;
  float3 colour;  // at the game's diffuse scale (rt_scene.hlsli LightArriving)
  uint kind;  // dlaa_bridge.h RtLight::kind
};

struct FireCorner {
  float3 place;  // as the ray structure has it
  float2 uv;
};

#if defined(RT_HIT_MATERIALS)
StructuredBuffer<float4> fire_boxes : register(t0, space3);  // rt_kept_boxes.cs_6_5.hlsl's
ByteAddressBuffer fire_instances : register(t8);             // the scene's descs as rt_place wrote them, their places from the map's origin
RWStructuredBuffer<float4> fire_build_rows : register(u7);   // rt_place's build_rows and
RWByteAddressBuffer fire_place_state : register(u8);         // its state
RWStructuredBuffer<HitEntry> fire_hit_entries : register(u0, space5);  // while FIRE_CLEAR and FIRE_PATCH write; the others read hit_entries
static const uint FIRE_PLACE_TABLE = 16u;  // rt_place STATE_TABLE

// The placement's place in rt_place's table of keys, the same while it stands still. [OURS OP-047's: RTXPT keeps a mesh's lights by its
// geometry instance (LBC:709-713).] The table keeps the key's first half alone; two things of one half: the later one has none.
uint FirePlaceOf(uint record, float3 place) {
  const uint key = PlaceKey(record, place, false).x;
  uint slot = key & (fire_place_entries - 1u);
  [loop]
  for (uint probe = 0u; probe < 32u; ++probe) {
    const uint found = fire_place_state.Load(FIRE_PLACE_TABLE + slot * 4u);
    if (found == key) return slot;
    if (found == 0u) break;
    slot = (slot + 1u) & (fire_place_entries - 1u);
  }
  return FIRE_NO_KEY;
}

HitSurface FireSurfaceOf(HitEntry entry, uint at) {
  if (entry.surface == HIT_SURFACE_BESIDE) return hit_own_surfaces[at];
  return hit_surfaces[entry.surface];
}

// Placement `index` of the scene. What is captured as drawn (siege towers, rams, ships, men) stands in no box: it gives no light, and
// its lamp keeps all of its own. A copy kept from an earlier frame has the burn it was drawn with last: right while nobody looks.
FireSlot FireSlotAt(uint index) {
  FireSlot slot = (FireSlot)0;
  slot.key = FIRE_NO_KEY;
  const uint first = hit_frame[0].entries_first;
  if (first == HIT_NO_ENTRIES || index >= fire_place_state.Load(0u)) return slot;
  const uint4 tail = fire_instances.Load4(index * 64u + 48u);
  const uint record = tail.x & 0xFFFFFFu;
  const HitEntry entry = hit_entries[first + index];
  // A mask of 0: no ray meets it (a swaying copy stands for it).
  if ((tail.x >> 24u) == 0u || entry.surface == 0u || ((records[record].z >> 16u) & (RECORD_ENTRY | RECORD_SMOKE | RECORD_GRASS)) != 0u) return slot;
  slot.form = MaterialFire(hit_materials[FireSurfaceOf(entry, first + index).material].form, entry.instance, slot.burn);
  if (slot.form == FIRE_NONE || !(slot.burn > 0.f)) return slot;
  const float4 low = fire_boxes[record * 2u];
  const float4 high = fire_boxes[record * 2u + 1u];
  if (!(low.w > 0.f)) return slot;
  slot.box_low = low.xyz;
  slot.box_high = high.xyz;
  slot.triangles = (uint)high.w;
  slot.first_corner = records[record].y;
  slot.maps = index;
  const float4 rows[3] = {asfloat(fire_instances.Load4(index * 64u)), asfloat(fire_instances.Load4(index * 64u + 16u)), asfloat(fire_instances.Load4(index * 64u + 32u))};
  const float3 place = float3(rows[0].w, rows[1].w, rows[2].w);
  slot.key = FirePlaceOf(record, place);
  const float3 from_eye = EyePlace(place);
  const float4 build[3] = {fire_build_rows[record * 3u], fire_build_rows[record * 3u + 1u], fire_build_rows[record * 3u + 2u]};
  [unroll]
  for (uint axis = 0u; axis < 3u; ++axis) {
    slot.rows[axis] = float4(rows[axis].xyz, from_eye[axis]);
    slot.box_rows[axis] = rows[axis].x * build[0] + rows[axis].y * build[1] + rows[axis].z * build[2] + float4(0.f, 0.f, 0.f, from_eye[axis]);
  }
  return slot;
}

// The game's diffuse scale: 0.004 with its HDR on, else 1; 0 is not known yet.
float FireDiffuseScale() {
  const float scale = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;
  return (scale > 0.f) ? scale : 1.f;
}

// From this frame's eye, as the slots' rows.
FireTorch FireTorchAt(uint index) {
  const ListedLight listed = ListedLightOf(index, false);
  const FireTorch torch = {listed.place.xyz, listed.place.w, listed.colour * FireDiffuseScale(), listed.kind};
  return torch;
}

FireCorner FireCornerAt(FireSlot slot, uint triangle_index, uint corner) {
  const uint at = slot.first_corner + triangle_index;
  const uint2 word = hit_corners[at].words[2u * corner].xy;
  const bool halves = slot.form == FIRE_BRANCH || slot.form == FIRE_LEAF;  // rt_material_hits.hlsli's uvs
  const FireCorner read = {asfloat(position_pool.Load3(at * 36u + corner * 12u)), halves ? MaterialHalves(word.x) : asfloat(word)};
  return read;
}

// The texels of `map` that the card holds; 0: none.
float2 FireMapTexels(uint material, uint map) {
  const uint id = MaterialTexture(hit_materials[material].textures[map], 0.f);
  uint descriptor;
  float2 size;
  uint mips;
  float own_level;
  if (!IS_HIT_TEXTURE(id) || !HeldHitTexture(id, descriptor, size, mips, own_level)) return 0.f;
  return max(floor(exp2(own_level - 0.5f * log2(size.x * size.y)) * size), 1.f);
}

// The texels of a placement's colour map (xy) and fire map (zw), finest level.
float4 FireTexels(FireSlot slot) {
  const uint at = hit_frame[0].entries_first + slot.maps;
  const uint material = FireSurfaceOf(hit_entries[at], at).material;
  return float4(FireMapTexels(material, MATERIAL_MAP_DIFFUSE), FireMapTexels(material, MATERIAL_MAP_FIRE));
}

// FireWeight at a point of a triangle, by the hits' own decode at the finest level that the card holds. Without a map that it reads there is
// no glow, here and at the hits: a stand-in's colour is no measure of how charred a wall is.
float FireGlowAt(FireSlot slot, uint triangle_index, float2 barycentrics, float2 uv, float time) {
  const uint at = hit_frame[0].entries_first + slot.maps;
  const HitEntry entry = hit_entries[at];
  const HitSurface surface = FireSurfaceOf(entry, at);
  const uint form = hit_materials[surface.material].form;
  if (any(FireTexels(slot) == 0.f)) return 0.f;
  if ((slot.form == FIRE_BRANCH || slot.form == FIRE_LEAF) && FireMapTexels(surface.material, MATERIAL_MAP_BURNT).x == 0.f) return 0.f;
  MaterialWords words;
  MaterialPoint hit = ReadHitPoint(entry, surface, slot.first_corner + triangle_index, HIT_LAYOUT_KINDS[surface.layout], barycentrics,
                                   float3x3(slot.rows[0].xyz, slot.rows[1].xyz, slot.rows[2].xyz), 0.f, words);
  hit.level = MATERIAL_FINEST;
  hit.second_level = MATERIAL_FINEST;
  hit.world_level = MATERIAL_FINEST;
  hit.leaf_level = MATERIAL_FINEST;
  const HitInputs inputs = {surface.material, surface.blend, float3(0.f, 0.f, 0.f)};
  MaterialFrame now = (MaterialFrame)0;
  now.time = time;
  const MaterialDecoded decoded = MaterialDecode(inputs, form, HitMaterialDraw(surface, form), now, hit);
  return FireWeight(decoded.fire_form, decoded.fire);
}

// A placement's own lights begin at `first` (NO_LIGHT: it gives none), its light per weight is `scale` (FirePackScale). In
// HitEntry::lights: the first light + 1; the scale's halves r and g; its b, with the form in bits 26 to 31 and what stood between.
void FireWriteEntry(uint index, uint first, uint2 scale, uint form, float burn) {
  const uint entries = hit_frame[0].entries_first;
  if (entries == HIT_NO_ENTRIES) return;
  const uint3 before = fire_hit_entries[entries + index].lights;
  fire_hit_entries[entries + index].lights = uint3(first + 1u, scale.x, (before.z & 0x03FF0000u) | scale.y | (form << 26u));
}
#else
static const uint LIGHT_LINEAR = 1u;  // rt_scene.hlsli's
static const uint FIRE_MAP_SETS = 4u;

StructuredBuffer<FireSlot> fire_slots : register(t0, space3);
StructuredBuffer<FireTorch> fire_torches : register(t1, space3);
StructuredBuffer<FireCorner> fire_corners : register(t2, space3);
StructuredBuffer<float> fire_diffuse_scales : register(t3, space3);
Texture2D<float4> fire_maps[FIRE_MAP_SETS] : register(t4, space3);
Texture2D<float4> fire_colour_maps[FIRE_MAP_SETS] : register(t8, space3);
Texture2D<float4> fire_burnt_maps[FIRE_MAP_SETS] : register(t12, space3);
SamplerState fire_sampler : register(s0, space3);

FireSlot FireSlotAt(uint slot) { return fire_slots[slot]; }

FireTorch FireTorchAt(uint torch) { return fire_torches[torch]; }

// The game's diffuse scale: 0.004 with its HDR on, else 1; 0 is not known yet.
float FireDiffuseScale() { return (fire_diffuse_scales[0] > 0.f) ? fire_diffuse_scales[0] : 1.f; }

FireCorner FireCornerAt(FireSlot slot, uint triangle_index, uint corner) {
  return fire_corners[slot.first_corner + triangle_index * 3u + corner];
}

// The texels of a placement's colour map (xy) and fire map (zw), finest level.
float4 FireTexels(FireSlot slot) {
  uint2 colour;
  uint2 fire;
  fire_colour_maps[NonUniformResourceIndex(slot.maps)].GetDimensions(colour.x, colour.y);
  fire_maps[NonUniformResourceIndex(slot.maps)].GetDimensions(fire.x, fire.y);
  return float4(colour, fire);
}

// The formula's inputs at `uv`, or their means over a footprint (`across`, `along`: SampleGrad's), one read a map and the
// fire map's two. The light list and the rays both read points (0, 0): the glow of the maps' means is not the mean glow.
FireInputs FireRead(FireSlot slot, float2 uv, float2 across, float2 along, float time) {
  const uint maps = NonUniformResourceIndex(slot.maps);
  const float2 fire_uv = FireUv(slot.form, uv);
  const float2 fire_across = FireUv(slot.form, across);
  const float2 fire_along = FireUv(slot.form, along);
  const float4 colour = fire_colour_maps[maps].SampleGrad(fire_sampler, uv, across, along);
  FireInputs inputs;
  inputs.colour = colour.rgb;
  inputs.alpha = colour.a;
  inputs.burnt = 0.f;
  if (slot.form == FIRE_BRANCH || slot.form == FIRE_LEAF) inputs.burnt = fire_burnt_maps[maps].SampleGrad(fire_sampler, uv, across, along).rgb;
  inputs.still = fire_maps[maps].SampleGrad(fire_sampler, fire_uv, fire_across, fire_along).zw;
  inputs.scroll = fire_maps[maps].SampleGrad(fire_sampler, fire_uv + float2(0.f, FIRE_SCROLL * time), fire_across, fire_along).x;
  inputs.burn = slot.burn;
  return inputs;
}

float FireGlowAt(FireSlot slot, uint triangle_index, float2 barycentrics, float2 uv, float time) {
  return FireWeight(slot.form, FireRead(slot, uv, 0.f, 0.f, time));
}

// A slot's patch: first light (NO_LIGHT: its hits give none), the scale (FirePackScale) and form << 16, the burn.
RWStructuredBuffer<uint4> fire_entries : register(u11, space3);
void FireWriteEntry(uint index, uint first, uint2 scale, uint form, float burn) {
  fire_entries[index] = uint4(first, scale.x, scale.y | (form << 16u), asuint(burn));
}
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_INPUTS_HLSLI_
