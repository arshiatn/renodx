/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "./blended_foliage.hpp"
#include "./dxbc.hpp"
#include "./rt_material_form_table.hpp"
#include "./rt_material_inputs.hpp"
#include "./rt_material_writers.hpp"

// The game's materials at ray hits (R-2386): what each texture and constant of its G-buffer pixel shaders is, by the names
// the shaders keep in their resource definitions (never by a slot: they differ from shader to shader), and where each
// shader binds it.
namespace twattila::rt_material {

enum class Role : uint8_t {
  DIFFUSE,
  NORMAL,
  GLOSS,            // x gloss, y reflectance
  SPECULAR_COLOUR,
  COLOUR_MASK,      // the three faction colours' weights
  SKIN_MASK,
  FIRE,
  BURNT_DIFFUSE,
  DAMAGED_DIFFUSE,
  DISSOLVE,
  ALPHA_MASK,       // rigidtileddirtmap*'s, at the second UV
  DETAIL,           // or MATERIAL_SECOND_COLOUR's: no writer has both
  ALPHA,
  SYMBOL,
  DECAL_MASK,
  DECAL_DIFFUSE,
  DECAL_NORMAL,
  DECAL_DIFFUSE_ARRAY,
  DECAL_NORMAL_ARRAY,
  DIRT_MAP,
  DIRT_MASK,
  BLOOD_MAP,
  SNOW_NORMALS,
  TREE_NORMAL_AND_DISPLACEMENT,
  WIND_NORMAL_0,
  WIND_NORMAL_1,
  BLEND_0,  // rigidtextureblend*'s eight
  BLEND_1,
  BLEND_2,
  BLEND_3,
  BLEND_4,
  BLEND_5,
  BLEND_6,
  BLEND_7,
  TERRAIN_ALBEDO,  // the terrain's
  TERRAIN_NORMAL,
  TERRAIN_GLOSS,
  TERRAIN_DIFFUSE_ARRAY,
  TERRAIN_NORMAL_ARRAY,
  TERRAIN_INDEX,
  TERRAIN_BLEND,
  TERRAIN_GLOBAL_BLEND,
  TERRAIN_MASK,
  TERRAIN_LIGHT_PARAMETERS,
  TERRAIN_FAR_DIFFUSE,
  TERRAIN_FAR_NORMAL,
  TERRAIN_LOW_NORMAL,
  TERRAIN_INFIELD_DIFFUSE,
  TERRAIN_INFIELD_NORMAL,
  TERRAIN_MIDDLE_COLOUR,
  TERRAIN_MIDDLE_NORMAL,
  TERRAIN_NEAR_COLOUR,
  TERRAIN_PAGE_TABLE,
  TERRAIN_PAGE_DIFFUSE,
  TERRAIN_PAGE_NORMAL,
};
constexpr size_t ROLE_COUNT = 55;

struct RoleName {
  std::string_view name;
  Role role = {};
};
constexpr auto ROLE_NAMES = std::to_array<RoleName>({
    {"s_diffuse_map", Role::DIFFUSE},
    {"s_diffuse", Role::DIFFUSE},
    {"s_diffuse_map_tree", Role::DIFFUSE},
    {"s_normal_map", Role::NORMAL},
    {"s_normal", Role::NORMAL},
    {"s_gloss_map", Role::GLOSS},
    {"s_specular_colour_map", Role::SPECULAR_COLOUR},
    {"s_colour_mask_map", Role::COLOUR_MASK},
    {"s_skin_mask_map", Role::SKIN_MASK},
    {"s_fire_map", Role::FIRE},
    {"s_diffuse_burn_map", Role::BURNT_DIFFUSE},
    {"burn_sampler", Role::BURNT_DIFFUSE},
    {"s_diffuse_damage_map", Role::DAMAGED_DIFFUSE},
    {"s_dissolve_map", Role::DISSOLVE},
    {"s_dissolve", Role::DISSOLVE},
    {"s_alpha_mask", Role::ALPHA_MASK},
    {"s_detail_map", Role::DETAIL},
    {"s_ambient_map", Role::DETAIL},
    {"s_alpha_map", Role::ALPHA},
    {"s_symbol_map", Role::SYMBOL},
    {"s_decal_mask", Role::DECAL_MASK},
    {"s_decal_diffuse", Role::DECAL_DIFFUSE},
    {"s_decal_normal", Role::DECAL_NORMAL},
    {"t_decal_diffuse_array", Role::DECAL_DIFFUSE_ARRAY},
    {"t_decal_normal_array", Role::DECAL_NORMAL_ARRAY},
    {"s_decal_dirt_map", Role::DIRT_MAP},
    {"s_decal_dirt_mask", Role::DIRT_MASK},
    {"s_decal_blood_map", Role::BLOOD_MAP},
    {"s_snow_normals", Role::SNOW_NORMALS},
    {"s_combined_normal_and_displacement", Role::TREE_NORMAL_AND_DISPLACEMENT},
    {"normal0_sampler", Role::WIND_NORMAL_0},
    {"normal1_sampler", Role::WIND_NORMAL_1},
    {"sampler0", Role::BLEND_0},
    {"sampler1", Role::BLEND_1},
    {"sampler2", Role::BLEND_2},
    {"sampler3", Role::BLEND_3},
    {"sampler4", Role::BLEND_4},
    {"sampler5", Role::BLEND_5},
    {"sampler6", Role::BLEND_6},
    {"sampler7", Role::BLEND_7},
    {"s_albedo_map", Role::TERRAIN_ALBEDO},
    {"s_terrain_normal_map", Role::TERRAIN_NORMAL},
    {"s_terrain_gloss_map", Role::TERRAIN_GLOSS},
    {"t_diffuse_array", Role::TERRAIN_DIFFUSE_ARRAY},
    {"t_normal_array", Role::TERRAIN_NORMAL_ARRAY},
    {"s_index_map", Role::TERRAIN_INDEX},
    {"s_blend_map", Role::TERRAIN_BLEND},
    {"t_global_blend", Role::TERRAIN_GLOBAL_BLEND},
    {"s_mask_map", Role::TERRAIN_MASK},
    {"t_mask_map", Role::TERRAIN_MASK},
    {"s_light_params", Role::TERRAIN_LIGHT_PARAMETERS},
    {"s_far_diffuse_map", Role::TERRAIN_FAR_DIFFUSE},
    {"s_far_normal_map", Role::TERRAIN_FAR_NORMAL},
    {"s_lf_normal_map", Role::TERRAIN_LOW_NORMAL},
    {"t_lf_normal_map", Role::TERRAIN_LOW_NORMAL},
    {"s_infield_diffuse_map", Role::TERRAIN_INFIELD_DIFFUSE},
    {"s_infield_normal_map", Role::TERRAIN_INFIELD_NORMAL},
    {"s_mid_distance_detail_map_colour", Role::TERRAIN_MIDDLE_COLOUR},
    {"s_mid_distance_detail_map_normal", Role::TERRAIN_MIDDLE_NORMAL},
    {"s_near_distance_detail_map_colour", Role::TERRAIN_NEAR_COLOUR},
    {"vtex_page_table_sampler", Role::TERRAIN_PAGE_TABLE},
    {"vtex_diffuse_cache_sampler", Role::TERRAIN_PAGE_DIFFUSE},
    {"vtex_normal_cache_sampler", Role::TERRAIN_PAGE_NORMAL},
});

// The constants a decode reads: the draw's own first, then the frame's (time and weather change under a kept placement).
enum class Constant : uint8_t {
  UNLIT,
  DISSOLVE_ENABLE,
  UNTEXTURED,
  SECOND_UV_TILE_INTERVAL,
  DECAL_UV_RECT,
  SECOND_CLASS_OBJECT,
  FACTION_COLOURS,
  TREE_TINTS,
  TREE_DISPLACEMENT_RADIUS,
  LEAF_TINTS,
  CAMPAIGN_TREE_FADE,
  GRASS_ALPHA,
  GRASS_FAR_ADDITION,
  GRASS_FAR_SCALE,
  CLOTH_FRONT_COLOUR,
  CLOTH_BACK_COLOUR,
  SAIL_SCALE,
  OUTPUT_GAMMA,
  BLEND_BUFFER,  // whole buffers: rigidtextureblend*'s layers, the terrain's
  BLEND_SCALES_BUFFER,
  TERRAIN_HEIGHT_BUFFER,
  TERRAIN_VERTEX_HEIGHT_BUFFER,
  TERRAIN_ARRAY_BUFFER,
  TERRAIN_MAPPING_BUFFER,
  TERRAIN_GLOBAL_MAPPING_BUFFER,
  TERRAIN_PAGES_BUFFER,
  TIME,
  WIND,
  SNOW,
  WEATHER,
  RAIN_GLOSS,
  RAIN_SPECULAR,
  RAIN_TERRAIN_GLOSS,
  RAIN_TERRAIN_SPECULAR,
  RAIN_TERRAIN_REFLECTANCE,
  WIND_DIRECTION,
  SEA_BED_LIGHT_SCATTER,  // water's own three: a draw's, though they stand last
  REFRACTION_LIGHT_SCATTER,
  TRANSPARENCY_SCALE,
};
constexpr size_t CONSTANT_COUNT = 39;
// A draw's own constant, not the frame's.
constexpr bool OfDraw(Constant constant) { return constant < Constant::TERRAIN_VERTEX_HEIGHT_BUFFER || constant >= Constant::SEA_BED_LIGHT_SCATTER; }
static_assert(static_cast<uint32_t>(Constant::SEA_BED_LIGHT_SCATTER) == MATERIAL_CONSTANT_SEA_BED_LIGHT_SCATTER);
static_assert(static_cast<uint32_t>(Constant::REFRACTION_LIGHT_SCATTER) == MATERIAL_CONSTANT_REFRACTION_LIGHT_SCATTER);
static_assert(static_cast<uint32_t>(Constant::TRANSPARENCY_SCALE) == MATERIAL_CONSTANT_TRANSPARENCY_SCALE);
static_assert(static_cast<uint32_t>(Constant::UNLIT) == MATERIAL_CONSTANT_UNLIT);
static_assert(static_cast<uint32_t>(Constant::DISSOLVE_ENABLE) == MATERIAL_CONSTANT_DISSOLVE_ENABLE);
static_assert(static_cast<uint32_t>(Constant::UNTEXTURED) == MATERIAL_CONSTANT_UNTEXTURED);
static_assert(static_cast<uint32_t>(Constant::SECOND_UV_TILE_INTERVAL) == MATERIAL_CONSTANT_SECOND_UV_TILE_INTERVAL);
static_assert(static_cast<uint32_t>(Constant::DECAL_UV_RECT) == MATERIAL_CONSTANT_DECAL_UV_RECT);
static_assert(static_cast<uint32_t>(Constant::FACTION_COLOURS) == MATERIAL_CONSTANT_FACTION_COLOURS);
static_assert(static_cast<uint32_t>(Constant::TREE_TINTS) == MATERIAL_CONSTANT_TREE_TINTS);
static_assert(static_cast<uint32_t>(Constant::LEAF_TINTS) == MATERIAL_CONSTANT_LEAF_TINTS);
static_assert(static_cast<uint32_t>(Constant::CAMPAIGN_TREE_FADE) == MATERIAL_CONSTANT_CAMPAIGN_TREE_FADE);
static_assert(static_cast<uint32_t>(Constant::GRASS_ALPHA) == MATERIAL_CONSTANT_GRASS_ALPHA);
static_assert(static_cast<uint32_t>(Constant::GRASS_FAR_ADDITION) == MATERIAL_CONSTANT_GRASS_FAR_ADDITION);
static_assert(static_cast<uint32_t>(Constant::GRASS_FAR_SCALE) == MATERIAL_CONSTANT_GRASS_FAR_SCALE);
static_assert(static_cast<uint32_t>(Constant::CLOTH_FRONT_COLOUR) == MATERIAL_CONSTANT_CLOTH_FRONT_COLOUR);
static_assert(static_cast<uint32_t>(Constant::CLOTH_BACK_COLOUR) == MATERIAL_CONSTANT_CLOTH_BACK_COLOUR);
static_assert(static_cast<uint32_t>(Constant::SAIL_SCALE) == MATERIAL_CONSTANT_SAIL_SCALE);
static_assert(static_cast<uint32_t>(Constant::OUTPUT_GAMMA) == MATERIAL_CONSTANT_OUTPUT_GAMMA);
static_assert(static_cast<uint32_t>(Constant::BLEND_BUFFER) == MATERIAL_CONSTANT_BLEND_BUFFER);
static_assert(static_cast<uint32_t>(Constant::BLEND_SCALES_BUFFER) == MATERIAL_CONSTANT_BLEND_SCALES_BUFFER);
static_assert(static_cast<uint32_t>(Constant::TERRAIN_HEIGHT_BUFFER) == MATERIAL_CONSTANT_HEIGHT_BUFFER);

struct ConstantName {
  std::string_view buffer;
  std::string_view name;  // empty: the whole buffer, from its start
  Constant constant = {};
};
constexpr auto CONSTANT_NAMES = std::to_array<ConstantName>({
    {"rigid_config_PS", "g_unlit", Constant::UNLIT},
    {"rigid_config_PS", "g_dissolve_enable", Constant::DISSOLVE_ENABLE},
    {"rigid_config_PS", "g_untextured", Constant::UNTEXTURED},
    {"rigid_config_PS", "g_uv2_tile_interval", Constant::SECOND_UV_TILE_INTERVAL},
    {"rigid_config_PS", "g_decal_uv_rect_coords", Constant::DECAL_UV_RECT},
    {"rigid_config_PS", "g_is_second_class_object", Constant::SECOND_CLASS_OBJECT},
    {"rigid_faction_colours", "faction_colours", Constant::FACTION_COLOURS},
    {"tree_billboard_constants", "g_tint_colours", Constant::TREE_TINTS},
    {"tree_billboard_constants", "g_tree_displacement_radius", Constant::TREE_DISPLACEMENT_RADIUS},
    {"vegetation_tint_colours", "g_tint_colours", Constant::LEAF_TINTS},
    {"campaign_tree_ps", "g_inv_lod_distance", Constant::CAMPAIGN_TREE_FADE},
    {"grass_PS", "g_alpha", Constant::GRASS_ALPHA},
    {"grass_PS", "g_far_addition", Constant::GRASS_FAR_ADDITION},
    {"grass_PS", "g_far_scale", Constant::GRASS_FAR_SCALE},
    {"cloth_PS", "g_fore_colour", Constant::CLOTH_FRONT_COLOUR},
    {"cloth_PS", "g_back_colour", Constant::CLOTH_BACK_COLOUR},
    {"sail_PS", "sail_scale", Constant::SAIL_SCALE},
    {"colorimetry_VS_PS", "g_gamma_output", Constant::OUTPUT_GAMMA},
    {"texture_blend_PS", "", Constant::BLEND_BUFFER},
    {"texture_scale", "", Constant::BLEND_SCALES_BUFFER},
    {"ps_height_map_cb", "", Constant::TERRAIN_HEIGHT_BUFFER},
    {"vs_height_map_cb", "", Constant::TERRAIN_VERTEX_HEIGHT_BUFFER},
    {"ps_texture_array_cb", "", Constant::TERRAIN_ARRAY_BUFFER},
    {"ps_mapping_array", "", Constant::TERRAIN_MAPPING_BUFFER},
    {"ps_global_blend_mapping_array", "", Constant::TERRAIN_GLOBAL_MAPPING_BUFFER},
    {"cbTerrainVirtualTexture", "", Constant::TERRAIN_PAGES_BUFFER},
    {"camera_VS_PS", "time_in_sec", Constant::TIME},
    {"weather_shared", "g_wind", Constant::WIND},
    {"weather_shared", "g_snowing_intensity", Constant::SNOW},
    {"weather_shared", "g_weather_type", Constant::WEATHER},
    {"weather_shared", "g_rain_specular_glosiness", Constant::RAIN_GLOSS},
    {"weather_shared", "g_rain_specular_strength", Constant::RAIN_SPECULAR},
    {"weather_shared", "g_rain_terrain_specular_glosiness", Constant::RAIN_TERRAIN_GLOSS},
    {"weather_shared", "g_rain_terrain_specular_strength", Constant::RAIN_TERRAIN_SPECULAR},
    {"weather_shared", "g_rain_terrain_reflectivity", Constant::RAIN_TERRAIN_REFLECTANCE},
    {"wind_PS", "wind_direction_PS", Constant::WIND_DIRECTION},
    {"lighting_VS_PS", "g_sea_bed_light_scatter", Constant::SEA_BED_LIGHT_SCATTER},
    {"lighting_VS_PS", "g_refraction_light_scatter", Constant::REFRACTION_LIGHT_SCATTER},
    {"OceanSharedConstants", "g_transparency_exponential_scale", Constant::TRANSPARENCY_SCALE},
});

constexpr uint8_t NO_SLOT = 0xFF;
constexpr uint8_t NO_PLACE = 0xFF;

// A draw's constants on their way to a hit (rt_surface_constants): the registers of its pixel shader's buffers that hold them.
constexpr size_t MAX_CONSTANT_RANGES = 8;
constexpr uint32_t MAX_CONSTANT_REGISTERS = 32;
struct ConstantRange {
  uint8_t slot = 0;
  uint16_t first = 0;  // register of 16 bytes
  uint16_t count = 0;
};

// A constant's register slot and byte offset.
struct Place {
  uint8_t slot = NO_SLOT;
  uint16_t offset = 0;
};

// Where a pixel shader binds its material: a shader resource slot a role with the slot of the sampler it is read with, a place a
// constant it reads (NO_SLOT: none).
struct Map {
  Family family = {};
  std::array<uint8_t, ROLE_COUNT> textures = {};
  std::array<uint8_t, ROLE_COUNT> samplers = {};  // NO_SLOT: D3D11's default sampler
  std::array<Place, CONSTANT_COUNT> constants = {};
  uint32_t form = MATERIAL_KIND_FLOOR;
  // The draw's own constants (OfDraw): their registers, and where each constant's first float is among them
  // (NO_PLACE: it reads none). None for MATERIAL_KIND_FLOOR.
  std::array<ConstantRange, MAX_CONSTANT_RANGES> ranges = {};
  uint32_t range_count = 0;
  uint32_t registers = 0;
  std::array<uint8_t, CONSTANT_COUNT> places = {};

  [[nodiscard]] uint8_t Slot(Role role) const { return textures[static_cast<size_t>(role)]; }
};

// Leaves and grass that the game blends (blended_foliage.hpp) are the plants of the G-buffer: one material near the camera and far from it.
inline std::optional<Family> FamilyOf(uint32_t shader_hash) {
  shader_hash = blended_foliage::SolidOf(shader_hash);
  const auto writer = std::ranges::lower_bound(WRITERS, shader_hash, {}, &Writer::hash);
  if (writer == WRITERS.end() || writer->hash != shader_hash) return {};
  return writer->family;
}

inline uint32_t FormOf(uint32_t shader_hash) {
  shader_hash = blended_foliage::SolidOf(shader_hash);
  const auto writer = std::ranges::lower_bound(WRITER_FORMS, shader_hash, {}, &WriterForm::hash);
  if (writer != WRITER_FORMS.end() && writer->hash == shader_hash) return writer->form;
  const auto water = std::ranges::lower_bound(WATER_FORMS, shader_hash, {}, &WriterForm::hash);
  return (water != WATER_FORMS.end() && water->hash == shader_hash) ? water->form : MATERIAL_KIND_FLOOR;
}

inline Map ReadMap(const dxbc::Reflection& reflection, Family family, uint32_t form = MATERIAL_KIND_FLOOR) {
  Map map = {.family = family, .form = form};
  map.textures.fill(NO_SLOT);
  map.samplers.fill(NO_SLOT);
  map.places.fill(NO_PLACE);
  for (const auto& [name, role] : ROLE_NAMES) {
    if (const auto* binding = reflection.FindBinding(name, dxbc::Reflection::KIND_TEXTURE); binding != nullptr) {
      map.textures[static_cast<size_t>(role)] = static_cast<uint8_t>(binding->slot);
      // The two arrays have no sampler of their name: the game reads them with the single decal's.
      const std::string_view sampler_name = (role == Role::DECAL_DIFFUSE_ARRAY)  ? "s_decal_diffuse"
                                            : (role == Role::DECAL_NORMAL_ARRAY) ? "s_decal_normal"
                                                                                 : name;
      if (const auto* sampler = reflection.FindBinding(sampler_name, dxbc::Reflection::KIND_SAMPLER); sampler != nullptr) {
        map.samplers[static_cast<size_t>(role)] = static_cast<uint8_t>(sampler->slot);
      }
    }
  }
  std::vector<ConstantRange> ranges;
  for (const auto& [buffer, name, constant] : CONSTANT_NAMES) {
    const auto* binding = reflection.FindBinding(buffer, dxbc::Reflection::KIND_CONSTANT_BUFFER);
    if (binding == nullptr) continue;
    const auto variable = std::ranges::find_if(reflection.variables, [&](const dxbc::Reflection::Variable& candidate) {
      return candidate.used && reflection.buffers[candidate.buffer].name == buffer && (name.empty() || candidate.name == name);
    });
    if (variable == reflection.variables.end()) continue;
    map.constants[static_cast<size_t>(constant)] = {.slot = static_cast<uint8_t>(binding->slot),
                                                    .offset = static_cast<uint16_t>(name.empty() ? 0 : variable->offset)};
    if ((form & MATERIAL_KIND) == MATERIAL_KIND_FLOOR || !OfDraw(constant)) continue;
    uint32_t end = variable->offset + variable->size;
    if (name.empty()) {
      for (const auto& other : reflection.variables) {
        if (other.used && reflection.buffers[other.buffer].name == buffer) end = std::max(end, other.offset + other.size);
      }
    }
    const uint32_t first = map.constants[static_cast<size_t>(constant)].offset / 16u;
    ranges.push_back({.slot = static_cast<uint8_t>(binding->slot), .first = static_cast<uint16_t>(first), .count = static_cast<uint16_t>(((end + 15u) / 16u) - first)});
  }
  std::ranges::sort(ranges, {}, [](const ConstantRange& range) { return std::pair(range.slot, range.first); });
  std::vector<ConstantRange> merged;
  for (const ConstantRange& range : ranges) {
    if (!merged.empty() && merged.back().slot == range.slot && range.first <= merged.back().first + merged.back().count) {
      merged.back().count = static_cast<uint16_t>(std::max(merged.back().first + merged.back().count, range.first + range.count) - merged.back().first);
    } else {
      merged.push_back(range);
    }
  }
  uint32_t registers = 0;
  for (const ConstantRange& range : merged) registers += range.count;
  if (merged.size() > MAX_CONSTANT_RANGES || registers > MAX_CONSTANT_REGISTERS) {
    map.form = MATERIAL_KIND_FLOOR;
    return map;
  }
  std::ranges::copy(merged, map.ranges.begin());
  map.range_count = static_cast<uint32_t>(merged.size());
  map.registers = registers;
  for (size_t constant = 0; constant < CONSTANT_COUNT; ++constant) {
    if (!OfDraw(static_cast<Constant>(constant))) continue;
    const auto& [slot, offset] = map.constants[constant];
    uint32_t before = 0;
    for (const ConstantRange& range : merged) {
      if (slot == range.slot && offset / 16u >= range.first && offset / 16u < uint32_t{range.first} + range.count) {
        map.places[constant] = static_cast<uint8_t>(((before + (offset / 16u) - range.first) * 4u) + ((offset % 16u) / 4u));
      }
      before += range.count;
    }
  }
  return map;
}

namespace internal {

static std::shared_mutex maps_mutex;
static std::unordered_map<uint32_t, Map> maps;  // by the game's hash
static std::unordered_map<uint32_t, Map> unlisted_maps;  // the same of shaders FamilyOf does not know
// By an input layout's address, a bit a Layout: the mesh has that layout's packed vectors in the formats a hit keeps exactly.
static std::unordered_map<const void*, uint32_t> exact_layouts;

// A new pipeline (inside utils::pipeline's map lock). Its hash is the game's, also where the add-on patched the code before
// D3D11 got it (the grass writer's fade): utils::pipeline keeps it, and a patch leaves the resource definitions as they are.
inline void OnInitPipeline(renodx::utils::pipeline::PipelineInfo* info, uint32_t subobject_count,
                           const reshade::api::pipeline_subobject* subobjects) {
  if (info->device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    if (subobject.type != reshade::api::pipeline_subobject_type::input_layout) continue;
    const std::span elements(static_cast<const reshade::api::input_element*>(subobject.data), subobject.count);
    uint32_t exact = 0;
    for (size_t layout = 0; layout < LAYOUT_COUNT; ++layout) {
      const bool all = std::ranges::all_of(PACKED_INPUTS, [&](const PackedInput& packed) {
        if (static_cast<size_t>(packed.layout) != layout) return true;
        return std::ranges::any_of(elements, [&](const reshade::api::input_element& element) {
          return element.semantic != nullptr && element.semantic == packed.semantic && element.semantic_index == packed.index
                 && std::ranges::find(packed.formats, static_cast<uint32_t>(element.format)) != packed.formats.end();
        });
      });
      exact |= (all ? 1u : 0u) << layout;
    }
    const std::unique_lock lock(maps_mutex);
    exact_layouts.insert_or_assign(reinterpret_cast<const void*>(static_cast<uintptr_t>(info->pipeline.handle)), exact);
  }
  for (const auto& details : info->shader_details) {
    if (details.stage != reshade::api::pipeline_stage::pixel_shader || details.subobject_index >= subobject_count) continue;
    const auto* desc = static_cast<const reshade::api::shader_desc*>(subobjects[details.subobject_index].data);
    const std::span<const uint8_t> code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    const auto reflection = dxbc::ReadReflection(code);
    if (!reflection) {
      // The add-on's own builds are stripped; every one of the game's packed shaders has its definitions.
      const bool replaced = std::ranges::find(info->replaced_shader_subobject_indexes, details.subobject_index)
                            != info->replaced_shader_subobject_indexes.end();
      uint32_t targets = 0;
      dxbc::SignatureElement unused;
      dxbc::FindSignatureElement(code, {.offsets = dxbc::ReadChunks(code)}, "OSGN", [&](const dxbc::SignatureElement& element, uint32_t) {
        targets += (element.name == "SV_Target" || element.name == "SV_TARGET" ? 1u : 0u);
        return false;
      }, &unused);
      if (!replaced && targets >= 3) {
        renodx::utils::log::w(std::format("[Total War] Hit materials: pixel shader 0x{:08X} writes {} targets and has no resource definitions: its material is not known.",
                                          details.shader_hash, targets));
      }
      continue;
    }
    // A writer the list does not have (a newer mod's) keeps its colour map: Remix's legacy material [NV: dxvk-remix
    // rtx_materials.h:609-640].
    const auto family = FamilyOf(details.shader_hash);
    if (!family && reflection->FindBinding("s_diffuse_map", dxbc::Reflection::KIND_TEXTURE) == nullptr) continue;
    const uint32_t form = FormOf(details.shader_hash);
    const Map map = ReadMap(*reflection, family.value_or(Family{}), form);
    if (map.form != form) {
      renodx::utils::log::w(std::format("[Total War] Hit materials: pixel shader 0x{:08X} spreads its constants over more than {} ranges or {} registers: the rays take its colour map alone.",
                                        details.shader_hash, MAX_CONSTANT_RANGES, MAX_CONSTANT_REGISTERS));
    }
    const std::unique_lock lock(maps_mutex);
    (family ? maps : unlisted_maps).insert_or_assign(details.shader_hash, map);
  }
}

}  // namespace internal

// Whether a mesh drawn with the game's input layout `bound` has the packed vectors of `layout` exactly.
inline bool ExactInputs(const void* bound, Layout layout) {
  const std::shared_lock lock(internal::maps_mutex);
  const auto found = internal::exact_layouts.find(bound);
  return found != internal::exact_layouts.end() && ((found->second >> static_cast<uint32_t>(layout)) & 1u) != 0u;
}

// The map of a pixel shader the game has made that FamilyOf does not know: MATERIAL_KIND_FLOOR with its colour map.
inline std::optional<Map> FindUnlistedMap(uint32_t shader_hash) {
  const std::shared_lock lock(internal::maps_mutex);
  const auto found = internal::unlisted_maps.find(shader_hash);
  return (found != internal::unlisted_maps.end() ? std::optional(found->second) : std::nullopt);
}

// The map of a listed pixel shader the game has made; none: not listed, or not made yet.
inline std::optional<Map> FindMap(uint32_t shader_hash) {
  const std::shared_lock lock(internal::maps_mutex);
  const auto found = internal::maps.find(shader_hash);
  return (found != internal::maps.end() ? std::optional(found->second) : std::nullopt);
}

// Before the game makes its shaders.
inline void Install() {
  renodx::utils::pipeline::RegisterOnInitCallback(internal::OnInitPipeline);
}

inline void Uninstall() {
  renodx::utils::pipeline::UnregisterOnInitCallback(internal::OnInitPipeline);
}

}  // namespace twattila::rt_material
