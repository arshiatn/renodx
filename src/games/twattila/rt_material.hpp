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

#include <include/reshade.hpp>

#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "./dxbc.hpp"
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
  DETAIL,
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
};
constexpr size_t CONSTANT_COUNT = 36;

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
});

constexpr uint8_t NO_SLOT = 0xFF;

// A constant's register slot and byte offset.
struct Place {
  uint8_t slot = NO_SLOT;
  uint16_t offset = 0;
};

// Where a pixel shader binds its material: a shader resource slot a role, a place a constant it reads (NO_SLOT: none).
struct Map {
  Family family = {};
  std::array<uint8_t, ROLE_COUNT> textures = {};
  std::array<Place, CONSTANT_COUNT> constants = {};

  [[nodiscard]] uint8_t Slot(Role role) const { return textures[static_cast<size_t>(role)]; }
};

inline std::optional<Family> FamilyOf(uint32_t shader_hash) {
  const auto writer = std::ranges::lower_bound(WRITERS, shader_hash, {}, &Writer::hash);
  if (writer == WRITERS.end() || writer->hash != shader_hash) return {};
  return writer->family;
}

inline Map ReadMap(const dxbc::Reflection& reflection, Family family) {
  Map map = {.family = family};
  map.textures.fill(NO_SLOT);
  for (const auto& [name, role] : ROLE_NAMES) {
    if (const auto* binding = reflection.FindBinding(name, dxbc::Reflection::KIND_TEXTURE); binding != nullptr) {
      map.textures[static_cast<size_t>(role)] = static_cast<uint8_t>(binding->slot);
    }
  }
  for (const auto& [buffer, name, constant] : CONSTANT_NAMES) {
    const auto* binding = reflection.FindBinding(buffer, dxbc::Reflection::KIND_CONSTANT_BUFFER);
    if (binding == nullptr) continue;
    const auto variable = std::ranges::find_if(reflection.variables, [&](const dxbc::Reflection::Variable& candidate) {
      return candidate.used && reflection.buffers[candidate.buffer].name == buffer && (name.empty() || candidate.name == name);
    });
    if (variable == reflection.variables.end()) continue;
    map.constants[static_cast<size_t>(constant)] = {.slot = static_cast<uint8_t>(binding->slot),
                                                    .offset = static_cast<uint16_t>(name.empty() ? 0 : variable->offset)};
  }
  return map;
}

namespace internal {

static std::shared_mutex maps_mutex;
static std::unordered_map<uint32_t, Map> maps;  // by the game's hash

// A new pipeline (inside utils::pipeline's map lock). Its hash is the game's, also where the add-on patched the code before
// D3D11 got it (the grass writer's fade): utils::pipeline keeps it, and a patch leaves the resource definitions as they are.
inline void OnInitPipeline(renodx::utils::pipeline::PipelineInfo* info, uint32_t subobject_count,
                           const reshade::api::pipeline_subobject* subobjects) {
  if (info->device->get_api() != reshade::api::device_api::d3d11) return;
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
    if (const auto family = FamilyOf(details.shader_hash); family) {
      const Map map = ReadMap(*reflection, *family);
      const std::unique_lock lock(maps_mutex);
      maps.insert_or_assign(details.shader_hash, map);
    }
  }
}

}  // namespace internal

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
