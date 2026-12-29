/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../utils/settings.hpp"
#include "./credits.hpp"
#include "./feature_settings.hpp"
#include "./lighting_settings.hpp"
#include "./ray_regeneration.hpp"
#include "./rays_preset.hpp"
#include "./rt_scene.hpp"
#include "./settings_pages.hpp"
#include "./vertex_fetch.hpp"

// Graphics 1 of 2 (ATN; Attila's, and with Bindings another game's): one section per job (anti-aliasing, shadows, ambient occlusion, Global Illumination,
// reflections, ray tracing), each with a method slider and only that method's settings, the less important ones under
// More Options. Every setting keeps its key (saved settings and presets stay as they are): this file only moves them,
// hides them and renames them. The method sliders hold nothing themselves: they read and write the keys that decide
// the method, so a loaded preset shows through at once.
namespace twattila::graphics_page {

using renodx::utils::settings::Setting;
using renodx::utils::settings::SettingValueType;

// The RT/PT preset (RAYS_PRESET) and Values: rays_preset.hpp.

// RAYS_PRESET as a game's defaults of what the methods leave (Warhammer III, Pharaoh); the methods themselves (sun
// shadows, Path-Traced AO, Global Illumination and its strength, reflections) stay off, and so do Fog Shadows (with an
// upscaler it traces with every method off) and Specular Occlusion (Experimental; it acts only beside another ray-traced
// effect). Before Apply: the page's Reset reads the defaults as it is built.
inline void SetRaysPresetDefaults(std::vector<Setting*>* settings) {
  constexpr std::array<std::string_view, 7> RAY_METHODS = {"RayTracedSunShadows", "RayTracedPathAmbient", "RayTracedLightBounce",
                                                           "light_bounce_strength", "RayTracedReflections", "RayTracedFogShadows",
                                                           "RayTracedSpecularOcclusion"};
  for (Setting* setting : *settings) {
    const auto preset = std::ranges::find(RAYS_PRESET, setting->key, &Values::value_type::first);
    if (preset != RAYS_PRESET.end() && std::ranges::find(RAY_METHODS, setting->key) == RAY_METHODS.end()) {
      setting->default_value = preset->second;
    }
  }
}

// The page's sections and colours, ClearSavedRows, Note, EmptyLine and MoreOptions: settings_pages.hpp.

// What the page says that is true of one game only.
struct Texts {
  // The anti-aliasing methods' names by value, all of them: a saved value is clamped to these at each start.
  std::array<const char*, 8> aa_labels;
  const char* aa_tooltip;
  // The red line under Anti-Aliasing: the in-game anti-aliasing the upscalers and frame generation need.
  const char* in_game_aa_note = "In-game Anti-Aliasing must be Off for DLSS, FSR, XeSS and Frame Generation.";
  const char* reset_tooltip;
  const char* no_rays_tooltip;
  const char* rays_tooltip;
  const char* shadow_tooltip;
  const char* ao_tooltip;
  const char* ao_paths_label = "Path-Traced (ReSTIR GI)";
  const char* specular_occlusion_label = "Ray-Traced Specular Occlusion";
  const char* water_caustics_label = "Water Caustics";
  const char* water_reflections_label = "Water Reflections";
  const char* water_reflections_tooltip = "";  // Empty: the row's own.
  const char* fog_shadows_label = "Fog Shadows";
  const char* fog_shadows_tooltip = "";  // Empty: the row's own.
  const char* light_glow_label = "";     // Empty: the row's own.
  const char* light_glow_tooltip = "";   // Empty: the row's own.
  const char* replace_maps_tooltip =
      "The sun's shadows from rays alone, so Softness shows in full. Smoke, clouds and hills keep the game's.\n"
      "Off: the rays' shadows on top of the game's shadow maps and contact shadows.";
  // Global Illumination's first line (what bounces), then its methods (GT-VBGI's only where the game has it), then the end.
  const char* gi_tooltip_start = "Sunlit ground, walls and soldiers bounce their light and colour into nearby shadows.\n";
  const char* gi_tooltip_end = "";
  const char* coloured_shadows_tooltip = "";      // Empty: the row's own.
  const char* rays_a_pixel_shadows_tooltip = "";  // Empty: the row's own.
  const char* rays_a_pixel_paths_tooltip = "";    // Empty: the row's own.
  const char* object_motion_tooltip =
      "Soldiers, props and cloth tell the upscaler how they move: sharper while they move.\n"
      "Off: faster with many soldiers on screen (they can smear a little when moving).";
  const char* effects_at_output_tooltip =
      "While the upscaler renders below 100%, ambient occlusion, Light Bounce, reflections and shadow softness\n"
      "keep their 100% detail. Looks better, can cost some performance.";
  const char* dlss_preset_tooltip =
      "K: the fastest. M: sharper, a little slower. L (default): the sharpest, the slowest.\n"
      "RTX 20 / 30: M takes about twice as long as K, L nearly three times.\n"
      "NVIDIA's: K at 100%, Quality and Balanced, M at Performance, L at Ultra Performance.";
  const char* reflections_tooltip =
      "Reflections on water, armour and metal. Need in-game Screen Space Reflections on.\n"
      "Game's SSR: the original. FidelityFX SSSR: AMD's hierarchical ray march, exact, no gaps, reaching\n"
      "across the screen, usually faster. DXR: from rays, also what is off screen or hidden. Needs an upscaler.";
  const char* reflections_middle_label = "FidelityFX SSSR";
  const char* reflections_rays_label = "Ray-Traced (DXR)";
  const char* untraced_casters_tooltip = "Ropes, and objects the game tessellates (its Tessellation on), also cast ray-traced shadows.";
  const char* units_range_label = "";    // Empty: the row's own (soldiers and horses).
  const char* units_range_tooltip = "";  // Empty: the row's own.
};

inline constexpr Texts ATTILA_TEXTS = {
    .aa_labels = {"Off", "SMAA", "CMAA2", "SMAA T2x", "TAA", "DLSS", "FSR", "XeSS"},
    .aa_tooltip = "Smooths jagged edges; turn the in-game anti-aliasing off. SMAA, CMAA2: sharp. SMAA T2x, TAA: steadier, softer.\n"
                  "Upscalers: DLSS (NVIDIA RTX, the best), FSR (AMD FSR Upscaling, any GPU; FSR 4 from Radeon RX 6000 on),\n"
                  "XeSS (Intel's XeSS-SR, any GPU).\n"
                  "Every ray-traced effect needs an upscaler. Upscalers need renodx-tw-dlaa64.exe and its DLLs in the game folder.",
    .reset_tooltip = "Everything on this page but Anti-Aliasing and Upscaling back to the game's: its SSAO, SSR and water.\n"
                     "The rest at its default.",
    .no_rays_tooltip = "Bend Screen-Space Shadows (Length 480), FidelityFX SSSR, GT-VBAO and GT-VBGI at their Recommended\n"
                       "settings. The rest of this page at its default.",
    .rays_tooltip = "Ray-traced shadows and reflections, path-traced ambient occlusion and Global Illumination at my\n"
                    "settings. The rest of this page at its default. Needs an upscaler (Anti-Aliasing above).\n"
                    "On NVIDIA also turns DLSS Ray Reconstruction on. Elsewhere Experimental, slower: its own denoisers.",
    .shadow_tooltip = "Game's Shadow Maps: the original. Bend Screen-Space Shadows: those plus fine contact shadows from\n"
                      "what is on screen (Bend Studio's; soldiers, weapons, grass).\n"
                      "DXR: DirectX Raytracing, every shadow from rays, the sun's and the torches' and fires', in place of\n"
                      "both. Needs an upscaler.",
    .ao_tooltip = "Soft shadows in corners and where objects meet the ground. Keep in-game SSAO on for all of these.\n"
                  "Game's SSAO: everything counts as solid, so soldiers and trees get dark halos.\n"
                  "GT-VBAO (Ground Truth AO with a visibility bitmask): objects have a thickness, so light gets behind\n"
                  "thin ones.\n"
                  "RTAO: from rays through the scene, in place of both. Needs an upscaler.\n"
                  "ReSTIR GI: Global Illumination's paths bring the sky's light in place of the game's ambient;\n"
                  "turns it on below. Needs an upscaler.",
};

inline constexpr std::array<int, 8> ALL_AA_METHODS = {0, 1, 2, 3, 4, 5, 6, 7};

// What the page reads. The defaults are Attila's: a game without something says so here.
struct Bindings {
  feature_settings::AaSliders* aa = nullptr;
  feature_settings::SssSliders* sss = nullptr;
  rt_scene::Sliders* rt = nullptr;
  float* ssao_mode = nullptr;
  float* light_bounce_strength = nullptr;
  float* ssr_hierarchical = nullptr;  // FidelityFX SSSR's; null: the game's march and the rays only
  float* anti_lag = nullptr;  // AMD Anti-Lag 2 (anti_lag.hpp); null: no such row
  bool has_amd_reflections = false;   // a second method of that row (Attila 64: NVIDIA's, then AMD's whole one)
  // The smoke's shadows without rays (smoke_map.hpp); null: no such rows.
  float* smoke_strength = nullptr;
  float* smoke_quality = nullptr;
  // The game owns its scale (has_scale_rows false) and the addon can write it (`upscaling_mode_found`): Game's, DLAA, the upscalers'
  // modes, Custom; null: no such rows.
  float* upscaling_mode = nullptr;
  bool (*upscaling_mode_found)() = nullptr;
  float* below_100_detail = nullptr;  // Models as detailed as at 100% below it; null: no such row
  float* lod_bias_trilinear = nullptr;  // texture_lod_bias.hpp SetWrappingTrilinear; null: no such row
  float* placed_objects = nullptr;    // Placed meshes in a clip-space game (rt_core.hpp Host::placed_row); null: no such row
  // The sun's shadow from rays alone where they'd multiply its mask (off: Shadow Map Size under the rays too); null: no such row
  // (the rays replace the maps unless rays_multiply_maps).
  float* rays_replace_maps = nullptr;
  bool rays_replace_maps_tested = true;  // false: that row Experimental, off by default (no game run has shown it in this game yet)
  float* rays_units_out_of_view = nullptr;  // Casters from the shadow maps' draws, with rays' sun shadows; null: no such row
  bool units_out_of_view_tested = true;  // false: that row Experimental, off by default (no game run has shown it in this game yet)
  float* rays_skip_cascade_trees = nullptr;  // Under rays_replace_maps (if any): trees left out of the shadow maps; null: no such row
  float* rays_skip_cascades = nullptr;  // Under rays_replace_maps (if any; the rays' sun shadows): nothing drawn into the shadow maps; null: no such row
  float* rays_one_at_a_place = nullptr;  // A kept caster goes where another mesh is placed (dlaa_bridge.h RT_ONE_AT_A_PLACE); null: no such row
  float* rays_cascade_unit_cut_outs = nullptr;  // Units from the shadow maps' draws cut out by their mask; null: no such row; on by default: test its masks on the game's bytes before giving it
  float* rays_banner_light = nullptr;  // Every banner lets light through; null: no such row
  float* rays_branch_cut_outs = nullptr;  // Trunks and branches cut out in the rays as drawn; null: no such row; on by default as the units' above
  float* rays_unseen_cut_outs = nullptr;  // Cut-out masks no trace has shown drawn (rt_core.hpp PixelMask::row); null: no such row
  bool unseen_cut_outs_tested = false;  // true: on by default, not Experimental (a test ran its masks on the game's bytes)
  // Families drawn in no trace (rt_core.hpp SceneShader::held_row); null: no such row. Its start value is the row's default, so the
  // presets write it too (on where the rays replace the shadow maps that held these casters).
  float* rays_untraced_casters = nullptr;
  float* rays_hit_materials = nullptr;  // rt_material_table.hpp's; null: no such row
  float* rays_start_past = nullptr;  // Rays start past what hides a pixel from the camera; null: no such row
  float* rays_faded_parts = nullptr;  // Instances the game fades out stay out of the rays (rt_core.hpp Host::faded_row); null: no such row
  float* rays_trunks_as_drawn = nullptr;  // Tree trunks captured every frame as drawn (rt_core.hpp SceneShader::dynamic_row); null: no such row
  float* rays_smooth_edges = nullptr;  // The sun's and the torches' rays leave round things from their round shape; null: no such row
  float* engine_code = nullptr;  // Faster Game CPU Code (twattila/engine_code.hpp), any anti-aliasing; null: no such row
  Setting* pixel_trace = nullptr;      // The pixel trace's row, in the rays' extra options; null: elsewhere or none
  // The upscaler's optional inputs, rows under its More Options: Ray Reconstruction's, or a row's own is_visible.
  std::vector<Setting*> rr_inputs = {};
  float* rays_hills_out_of_view = nullptr;  // The terrain out of the view in the scene too; null: no such row
  bool hills_keep_far_shadows = false;  // that row is also what lets the campaign map's far shadows come from the rays alone (Troy, Pharaoh)
  float* rays_terrain_count_later = nullptr;  // rt_core.hpp Settings::terrain_count_later; null: no such row
  float* rays_grass_counts_later = nullptr;  // rt_core.hpp Settings::indirect_counts_later; null: no such row
  float* water_motion = nullptr;      // The fill's camera motion at the water's own depth; null: no such row
  float* scale_fix_gi_shadow = nullptr;  // Warhammer III: its GI grid and shadow blur below 100%
  // Object motion written by the game's own draws and the units' records (object_motion.hpp: the addon reads it at start);
  // null: no such row (Attila: always).
  float* motion_in_draw = nullptr;
  float* hud_layer = nullptr;  // Frame generation gets the HUD's own opacity (frame_generation.hpp InstallHudLayer); null: no such rows
  float* fetch_soldier_vertices = nullptr;  // object_motion.hpp SetFetchVertices (64-bit Attila); null: no such row
  float* motion_precision = nullptr;  // The motion textures' format (anti_aliasing.hpp Settings::motion_format); null: no such row
  bool path_torches = false;  // The host has the paths' torch rows (Torch Light in Path-Traced GI, Path-Traced Torch Light)
  // The host packs the light surface at its light draws (rt_core.hpp Host::torch_di_ask): Path-Traced Torch Light's row.
  bool torch_di = false;
  // Path-Traced (ReSTIR PT) on the Global Illumination slider (rt_scene.hpp UnifiedOn), with its rows and lines.
  bool unified = false;
  // The helper gives water at a ray's hit its own mirror (dlaa_bridge.h RT_WATER_HITS): River Mirror in Rays' row.
  bool river_mirror = false;
  // NRD Exact Light's row: measured in 64-bit Attila alone.
  bool nrd_exact = false;
  // The host keeps placed meshes (rt_core.hpp Host::keep_placed) and says which move: Keep Buildings and Trees Out of View's row.
  bool keep_seen_casters = false;
  // RT/PT Quality's row (rays_preset.hpp LEVEL_TABLES); the add-on calls RunLevelRule at each present and says when a slot changed.
  bool quality_levels = false;
  const Texts* texts = &ATTILA_TEXTS;
  std::span<const int> aa_methods = ALL_AA_METHODS;  // ascending
  // The status line under the anti-aliasing with any upscaler; null: the helper's (DLSS, FSR, XeSS).
  std::string (*upscaler_status)() = nullptr;
  // The upscaling mode, render scale, LOD bias, effects' resolution, object motion; false: the game owns its scale.
  bool has_scale_rows = true;
  bool has_dlss_auto = false;       // With the scale rows: DLSS's Auto mode (feature_settings.hpp AUTO_MODE).
  bool has_dlss_input = false;      // DLSS Input: a game whose readers of the lit scene are installed (InstallSceneReaders).
  bool has_dlss_sharpness = false;  // DLSS / XeSS Sharpness (anti_aliasing.hpp InstallSharpener).
  bool has_object_motion = false;  // Without the scale rows: Object Motion Vectors still has an effect.
  bool lod_bias_at_game_scale = false;  // Without the scale rows: Texture LOD Bias follows the game's own scale.
  bool has_foliage_light = true;  // Screen-space shadows know grass and leaves.
  bool foliage_light_tested = true;  // false: that row Experimental, off by default (no game run has shown it in this game yet)
  bool smoke_map_tested = true;  // false: the smoke's shadows without rays Experimental, off by default (as foliage_light_tested)
  bool smoke_shadows_tested = true;  // false: the rays' Smoke Shadows Experimental and left out of RT/PT (its default the game's to set)
  bool far_cards_tested = true;  // false: Sprite Soldier and Far Tree Shadows the same (their defaults the game's to set)
  bool sprites_tested = true;  // false: Sprite Soldier Shadows Experimental and left out of RT/PT (its default the game's to set)
  bool sprites_every_ray = false;  // the game's sprite soldiers can be met by every ray (SceneShader::standing_cards): that row Off, Sun Only, Every Ray
  bool water_caustics_tested = true;  // false: Water Caustics left out of RT/PT (its default the game's to set)
  float water_caustics_preset = 0.5f;  // Water Caustics in RT/PT
  bool banner_light_tested = true;  // false: Light Through All Banners left out of RT/PT (its default the game's to set)
  // RT/PT as Attila's whatever the *_tested flags above say (ATN 2026-11-14): the rows they leave out in it, Light Through
  // Foliage and the smoke's shadows without rays at Attila's defaults (both rest under the rays' sun shadows), Shadow
  // Casters Out of View on (as Warhammer III's). Their defaults and labels stay the game's.
  bool rays_preset_as_attila = false;
  bool has_path_ambient = true;  // The paths can take the sky's light from the game's ambient (rt_scene::InstallSunDraws).
  // false: Path-Traced Ambient left out of RT/PT (the ray-traced AO there, as without it): no game run has shown it here yet.
  bool path_ambient_tested = true;
  // Point light shadows have their own row (RT/PT turns it on); Fog Shadows, light in the fog and RIS stay off in that preset.
  bool lights_own_row = false;
  // Ray-traced reflections (rt_scene::AppendSettings' reflection_pass); false: the Reflections section only with FidelityFX
  // SSSR (ssr_hierarchical), the game's SSR and it.
  bool has_reflections = true;
  // The rays' AO in place of the game's AO and GT-VBAO, the page keeping GT-VBAO's setting under them (the add-on leaves
  // GT-VBAO out at present, as Attila's rt_ambient_alone); false: picking the rays turns GT-VBAO off (no such gate in the game).
  bool rays_replace_ao = true;
  // The rays' sun shadows always multiply the game's shadow maps (no rays_replace_maps row): Shadow Map Size stays under them.
  bool rays_multiply_maps = false;
  bool has_gtvbao = true;  // GT-VBAO (ssao_mode 1); false: the AO's methods are the game's and the rays' (Rome Remastered)
  // Bend's screen-space shadows (ScreenSpaceShadows); false: the shadows' methods are the game's maps and the rays' (sss read as off).
  bool has_screen_space_shadows = true;
  // GT-VBGI (light_bounce_strength with RayTracedLightBounce 0); false: Global Illumination's methods are off and the rays'
  // (the Unreal games: the strength is the rays' alone).
  bool has_gtvbgi = true;
  // false: the rays' and paths' methods of Shadows, Ambient Occlusion and Global Illumination named Experimental (no game
  // run has shown them in this game yet; the Unreal games).
  bool rays_tested = true;
  // false: GT-VBAO, Bend Screen-Space and GT-VBGI named Experimental (no game run has shown them in this game yet), their
  // rows' defaults the game's to set; No RT/PT (Recommended) still turns all three on (ATN: as Attila's).
  bool screen_space_tested = true;
  bool has_gi = true;      // Global Illumination's section; false: none, the rows it would hold kept hidden (Rome Remastered)
  // A fog the rays shade (rt_scene::InstallFogShadows or the game's own hook); false: the Fog Shadows row kept hidden and
  // left out of RT/PT (Divinity 2).
  bool has_fog_shadows = true;
  // Fog Shadows and Specular Occlusion defaulted to 1 here before 2026-11-16 (f41f04fd0: SetRaysPresetDefaults in Thrones,
  // Rome Remastered, Warhammer III, Pharaoh, Troy): presets that saved them with no ray-traced method on are cleared once.
  // Not flagged: Warhammer I and II set both off from their first page; Rome II set Fog Shadows off, and its Specular
  // Occlusion (1 from 11-13 to 11-16) binds nothing there.
  bool fog_shadows_defaulted_on = false;
  bool every_row = true;  // false: a row this page lists that the game lacks is no mistake, no log line (Rome Remastered)
};

enum AoMethod : int { AO_GAME, AO_GTVBAO, AO_RAYS, AO_PATHS };
enum ShadowMethod : int { SHADOW_GAME, SHADOW_SCREEN, SHADOW_RAYS };
enum GiMethod : int { GI_OFF, GI_GTVBGI, GI_RAYS, GI_PATHS, GI_UNIFIED };  // from GI_PATHS on: paths
// The first of them the helper's paths trace (rt_scene.hpp PathsTraced).
#if defined(RENODX_TW_TRACED_GI_FORM)
constexpr int GI_FIRST_PATHS = GI_RAYS;
#else
constexpr int GI_FIRST_PATHS = GI_PATHS;
#endif
enum ReflectionMethod : int { REFLECTION_GAME, REFLECTION_HIERARCHICAL, REFLECTION_AMD, REFLECTION_RAYS };

inline int AoMethodOf(const Bindings& b) {
  const bool brings_sky = b.has_path_ambient && rt_scene::PathsBringSky(*b.rt) && *b.light_bounce_strength > 0.f;
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Without an upscaler no ray runs, and with another mod's sun shader the game's ambient stays (rt_scene.hpp SettingsOf): the
  // method below draws, and its slider stays the player's.
  if (brings_sky && feature_settings::Upscaling(*b.aa) && !screen_space_shadows::AmbientNotAsExpected()) return AO_PATHS;
#else
  if (brings_sky) return AO_PATHS;
#endif
  if (b.rt->ambient_occlusion != 0.f) return AO_RAYS;
  return (*b.ssao_mode >= 1.f) ? AO_GTVBAO : AO_GAME;
}

inline int ShadowMethodOf(const Bindings& b) {
  if (b.rt->sun_shadows != 0.f) return SHADOW_RAYS;
  return (b.has_screen_space_shadows && b.sss->enabled != 0.f) ? SHADOW_SCREEN : SHADOW_GAME;
}

inline int GiMethodOf(const Bindings& b) {
  if (*b.light_bounce_strength <= 0.f || (!b.has_gtvbgi && b.rt->light_bounce == 0.f)) return GI_OFF;
  const int method = GI_GTVBGI + static_cast<int>(b.rt->light_bounce);
  return (method == GI_PATHS && b.unified && b.rt->unified != 0.f) ? GI_UNIFIED : method;
}

inline int ReflectionMethodOf(const Bindings& b) {
  if (b.rt->reflections != 0.f) return REFLECTION_RAYS;
  return (b.ssr_hierarchical != nullptr) ? static_cast<int>(*b.ssr_hierarchical) : REFLECTION_GAME;  // the row's own values
}

// The choices write what the method needs. Path-traced AO is Global Illumination's paths bringing the sky's light: it
// turns them on, and leaving them falls back to ray-traced AO (the game's ambient would come back with no AO on it).
// ReSTIR PT brings the sky's light itself: it sets path-traced AO, and another AO method ends it (ReSTIR GI then).
// Attila 64 has no row for it: every traced Global Illumination brings the sky, the AO slider is greyed meanwhile, and an AO method
// picked while no ray runs leaves the saved ReSTIR PT alone.
inline void ChooseAo(const Bindings& b, int method) {
#if defined(RENODX_TW_TRACED_GI_FORM)
  Values values;
#else
  Values values = {{"RayTracedPathAmbient", (method == AO_PATHS) ? 1.f : 0.f}};
  if (b.unified && method != AO_PATHS) values.emplace_back("PathTracedUnified", 0.f);
#endif
  // Without the add-on's GT-VBAO gate the rays' methods turn GT-VBAO off.
  if (method == AO_GAME || method == AO_GTVBAO || (method >= AO_RAYS && !b.rays_replace_ao)) values.emplace_back("ssao_mode", (method == AO_GTVBAO) ? 1.f : 0.f);
  values.emplace_back("RayTracedAmbientOcclusion", (method == AO_RAYS) ? 1.f : 0.f);
  if (method == AO_PATHS) {
    if (GiMethodOf(b) < GI_FIRST_PATHS) values.emplace_back("RayTracedLightBounce", 2.f);
    values.emplace_back("light_bounce_strength", std::max(*b.light_bounce_strength, 1.f));
  }
  renodx::utils::settings::UpdateSettings(values);
}

inline void ChooseShadows(int method) {
  // Screen-space shadows stay set under ray-traced ones: they come back without DLSS.
  Values values = {{"RayTracedSunShadows", (method == SHADOW_RAYS) ? 1.f : 0.f}};
  if (method != SHADOW_RAYS) values.emplace_back("ScreenSpaceShadows", (method == SHADOW_SCREEN) ? 1.f : 0.f);
  renodx::utils::settings::UpdateSettings(values);
}

inline void ChooseGi(const Bindings& b, int method) {
#if !defined(RENODX_TW_TRACED_GI_FORM)
  const bool leaves_paths = AoMethodOf(b) == AO_PATHS && method < GI_FIRST_PATHS;
#endif
  Values values = {
      {"light_bounce_strength", (method == GI_OFF) ? 0.f : std::max(*b.light_bounce_strength, 1.f)},
      {"RayTracedLightBounce", (method >= GI_RAYS) ? static_cast<float>(std::min<int>(method, GI_PATHS) - GI_GTVBGI) : 0.f},
  };
  if (b.unified) values.emplace_back("PathTracedUnified", (method == GI_UNIFIED) ? 1.f : 0.f);
#if !defined(RENODX_TW_TRACED_GI_FORM)
  if (method == GI_UNIFIED) {
    values.emplace_back("RayTracedPathAmbient", 1.f);
    values.emplace_back("RayTracedAmbientOcclusion", 0.f);
  }
  if (leaves_paths) {
    values.emplace_back("RayTracedPathAmbient", 0.f);
    values.emplace_back("RayTracedAmbientOcclusion", 1.f);
  }
#endif
  renodx::utils::settings::UpdateSettings(values);
}

inline void ChooseReflections(int method) {
  Values values = {{"RayTracedReflections", (method == REFLECTION_RAYS) ? 1.f : 0.f}};
  if (method != REFLECTION_RAYS) values.emplace_back("ssr_hierarchical", static_cast<float>(method));
  renodx::utils::settings::UpdateSettings(values);
}

constexpr const char* LEVEL_KEY = "RayTracingQuality";             // the level last chosen (QualityLevel); Custom is never saved
constexpr const char* LEVEL_TABLE_KEY = "RayTracingQualityTable";  // the table its rows were written with; 0: no key yet
constexpr const char* LEVEL_REFLECTIONS_KEY = "RayTracingQualityReflections";  // 1 at Low: it took the ray-traced reflections
constexpr const char* LEVEL_CAUSTICS_KEY = "RayTracingQualityCaustics";  // at Low: Water Caustics' strength before it took them

// RT/PT Quality's four saved rows, and what RunLevelRule needs. All of it on the present's thread, as the page.
struct LevelState {
  float chosen = LEVEL_NONE;
  float table = 0.f;
  float took_reflections = 0.f;
  float took_caustics = 0.f;
  bool rule_due = true;  // at the start and after each change of slot
  std::optional<Bindings> page;

  [[nodiscard]] int Chosen() const { return static_cast<int>(chosen); }
};
static LevelState level_state;

// Whether a row stands as `level` writes it. One the game or the card lacks is not asked. Ray Reconstruction: on, whichever model.
// Reflections and Water Caustics at Low alone: above it they are the player's.
inline bool FitsRow(const LevelRow& row, int level) {
  const Setting* setting = renodx::utils::settings::FindSetting(std::string(row.key));
  if (setting == nullptr) return true;
  if (row.key == RECONSTRUCTION_ROW) return !dlaa_bridge::OnNvidia() || setting->GetValue() != 0.f;
  return (level != LEVEL_LOW && (row.key == REFLECTIONS_ROW || row.key == CAUSTICS_ROW)) || setting->GetValue() == row.values[level - 1];
}

// Whether the settings stand as `level` of `table` writes them.
inline bool FitsLevel(const LevelTable& table, int level) {
  return std::ranges::all_of(table.rows, [level](const LevelRow& row) { return FitsRow(row, level); });
}

// The newest table's rows for `level`, the level and the table's number.
inline void WriteLevel(const Bindings& b, int level) {
  const bool leaves_low = level_state.Chosen() == LEVEL_LOW && level != LEVEL_LOW;
  Values values;
  for (const LevelRow& row : LEVEL_TABLES.front().rows) {
    const float value = row.values[level - 1];
    if (row.key == RECONSTRUCTION_ROW) {
      if (dlaa_bridge::OnNvidia() && b.aa->ray_reconstruction == 0.f) {  // on, the model is the player's
        values.emplace_back(row.key, value);
      }
    } else if (row.key == REFLECTIONS_ROW) {
      if (level == LEVEL_LOW && ReflectionMethodOf(b) == REFLECTION_RAYS) {
        ChooseReflections(REFLECTION_HIERARCHICAL);
        values.emplace_back(LEVEL_REFLECTIONS_KEY, 1.f);
      } else if (leaves_low) {
        if (level_state.took_reflections != 0.f) {
          ChooseReflections(REFLECTION_RAYS);
        }
        values.emplace_back(LEVEL_REFLECTIONS_KEY, 0.f);
      }
    } else if (row.key == CAUSTICS_ROW) {
      if (!FitsRow(row, level)) {  // at Low alone
        values.emplace_back(LEVEL_CAUSTICS_KEY, renodx::utils::settings::FindSetting(std::string(row.key))->GetValue());
        values.emplace_back(row.key, value);
      } else if (leaves_low) {
        if (level_state.took_caustics != 0.f && FitsRow(row, LEVEL_LOW)) {  // else turned on by hand at Low: they stay
          values.emplace_back(row.key, level_state.took_caustics);
        }
        values.emplace_back(LEVEL_CAUSTICS_KEY, 0.f);
      }
    } else {
      values.emplace_back(row.key, value);
    }
  }
  values.emplace_back(LEVEL_KEY, static_cast<float>(level));
  values.emplace_back(LEVEL_TABLE_KEY, static_cast<float>(LEVEL_TABLES.front().number));
  renodx::utils::settings::UpdateSettings(values);
}

// Whether RTXDI's passes light the torches, what Torch Light Quality is for: under ReSTIR PT, or for Path-Traced Torch Light where NVIDIA's
// NRD cleans it. Under Ray Reconstruction NEE-AT picks them [NV: RTXPT 1.9.0 Rtxpt/SampleUI.h:163, :345].
inline bool TorchQualityActs(const Bindings& b, bool reconstructs, bool restir_pt) {
  return restir_pt || (ShadowMethodOf(b) == SHADOW_RAYS && b.rt->local_lights != 0.f && b.rt->torch_di != 0.f && !reconstructs);
}

// Whether NVIDIA's NEE-AT lights them, what Torch Lists is for: the rest of what the helper lights.
inline bool TorchListsAct(const Bindings& b, bool reconstructs, bool restir_pt) {
  return ShadowMethodOf(b) == SHADOW_RAYS && b.rt->local_lights != 0.f && b.rt->torch_di != 0.f && !TorchQualityActs(b, reconstructs, restir_pt);
}

// Whether a row does something, asked of what `level` would make of the page: every level turns Ray Reconstruction on where it can run.
inline bool RowActs(const Bindings& b, std::string_view key, int level) {
  const int gi = GiMethodOf(b);
  const bool rays_reflect = ReflectionMethodOf(b) == REFLECTION_RAYS || level_state.took_reflections != 0.f;
  const bool reconstructs = dlaa_bridge::OnNvidia() && b.aa->method == 5.f && !dlaa_bridge::DlssRefused() && !dlaa_bridge::bridge.rr_refused;
  // The mode, or ReSTIR PT with NRD in ReSTIR GI's place (rt_scene::SettingsOf).
  const auto bounce_pt = [&b, reconstructs] {
    feature_settings::AaSliders aa = *b.aa;
    aa.ray_reconstruction = (reconstructs ? 1.f : 0.f);
    return rt_scene::SettingsOf(*b.rt, aa, 1.f).bounce_pt_full;
  };
  const bool unified = gi == GI_UNIFIED
                       && rt_scene::UnifiedOn(*b.rt, AoMethodOf(b) == AO_PATHS && !screen_space_shadows::AmbientNotAsExpected(), reconstructs);
  const bool restir_pt = unified || bounce_pt();
  if (key == RECONSTRUCTION_ROW) {
    return reconstructs
           && (ShadowMethodOf(b) == SHADOW_RAYS || AoMethodOf(b) >= AO_RAYS || gi >= GI_RAYS || (rays_reflect && level != LEVEL_LOW));
  }
  if (key == "RayTracedLightBounceResolution") return gi >= GI_RAYS && !reconstructs && !restir_pt;
  if (key == "AntiAliasingEffectsAtOutput") return feature_settings::Upscaling(*b.aa) && feature_settings::RenderScale(*b.aa) < 1.f;
  if (key == REFLECTIONS_ROW) return rays_reflect;
  if (key == "RayTracedReuseBalanced") return gi >= GI_PATHS && !reconstructs && !restir_pt;
  if (key == "PathTracingBounces") return gi >= GI_PATHS && !restir_pt;
  if (key == "RayTracedPathsByDlss") return gi >= GI_PATHS && reconstructs && !restir_pt;
  if (key == "RayTracedSharcUpdates") {
    // Wherever the cache's update runs [NV: RTXPT 303b408 Rtxpt\AdvancedSample.cpp:262 and its rows AdvancedSampleUI.cpp:508, one question for
    // both], under ReSTIR PT without traced reflections too: there it keeps the colours off the screen (rt_core.hpp, RT_PATH_SHARC).
    return gi >= GI_FIRST_PATHS && rt_scene::SHARC_READY && b.rt->sharc != 0.f && b.rt->sharc_form == 0.f;
  }
  if (key == "RayTracedTorchQuality") return TorchQualityActs(b, reconstructs, unified);
  if (key == "RayTracedNrdExact") {
    return !reconstructs && rt_scene::NrdChosen(*b.rt) && (gi >= GI_RAYS || (rays_reflect && level != LEVEL_LOW));
  }
  // Water Caustics is no ray's: Low is not offered for it alone.
  return key == "PathTracedUnifiedQuality" && restir_pt;
}

// Whether two levels differ in a row that does something at one of them.
inline bool LevelsDiffer(const Bindings& b, int left, int right) {
  return std::ranges::any_of(LEVEL_TABLES.front().rows, [&](const LevelRow& row) {
    return row.values[left - 1] != row.values[right - 1] && (RowActs(b, row.key, left) || RowActs(b, row.key, right));
  });
}

// The levels the page offers now, each one different from the next on High's side; High always.
inline std::vector<int> OfferedLevels(const Bindings& b) {
  std::vector<int> levels = {LEVEL_HIGH};
  if (LevelsDiffer(b, LEVEL_MEDIUM, LEVEL_HIGH)) levels.insert(levels.begin(), LEVEL_MEDIUM);
  if (LevelsDiffer(b, LEVEL_LOW, levels.front())) levels.insert(levels.begin(), LEVEL_LOW);
  if (LevelsDiffer(b, LEVEL_ULTRA, LEVEL_HIGH)) levels.push_back(LEVEL_ULTRA);
  return levels;
}

// The level the page stands at: the saved one while its rows fit it; without one the offered level whose rows fit, those that do
// something: ray-traced sun shadows alone are High's whatever the light cache's row says. LEVEL_NONE: Custom.
inline int CurrentLevel(const Bindings& b, const std::vector<int>& offered) {
  if (const int saved = level_state.Chosen(); saved != LEVEL_NONE) return FitsLevel(LEVEL_TABLES.front(), saved) ? saved : LEVEL_NONE;
  const auto fits = [&b](int level) {
    return std::ranges::all_of(LEVEL_TABLES.front().rows, [&](const LevelRow& row) { return FitsRow(row, level) || !RowActs(b, row.key, level); });
  };
  // High first: a page with nothing of the levels on it but defaults is High's.
  if (fits(LEVEL_HIGH)) return LEVEL_HIGH;
  const auto found = std::ranges::find_if(offered, fits);
  return (found != offered.end()) ? *found : LEVEL_NONE;
}

// Brings a saved level to the newest table, once after the start and after each change of slot, as soon as the card's maker is known.
// Rows changed by hand stay. It changes the settings in memory; the file follows with the next change on the page.
inline void RunLevelRule() {
  if (!level_state.rule_due || !level_state.page.has_value() || dlaa_bridge::gpu_vendor.load(std::memory_order_relaxed) == 0
      || renodx::utils::settings::IsPresetOff()) {
    return;
  }
  level_state.rule_due = false;
  const Bindings& b = *level_state.page;
  const LevelTable& newest = LEVEL_TABLES.front();
  int level = level_state.Chosen();
  const LevelTable* own = nullptr;
  if (level_state.table == 0.f) {
    // No key yet: of the levels only the RT/PT button's can have been pressed. Its methods are asked too: most of High's rows stand
    // at their defaults, so ray-traced sun shadows alone would count.
    const auto fitting = std::ranges::find_if(LEVEL_TABLES, [](const LevelTable& table) { return FitsLevel(table, LEVEL_HIGH); });
    if (fitting != LEVEL_TABLES.end() && ShadowMethodOf(b) == SHADOW_RAYS && AoMethodOf(b) == AO_PATHS && GiMethodOf(b) == GI_PATHS
        && ReflectionMethodOf(b) == REFLECTION_RAYS) {
      own = &*fitting;
    }
    level = (own != nullptr) ? LEVEL_HIGH : LEVEL_NONE;
  } else if (level != LEVEL_NONE && level_state.table < static_cast<float>(newest.number)) {
    const auto written_with = std::ranges::find(LEVEL_TABLES, static_cast<int>(level_state.table), &LevelTable::number);
    if (FitsLevel(newest, level)) {
      own = &newest;
    } else if (written_with != LEVEL_TABLES.end() && FitsLevel(*written_with, level)) {
      own = &*written_with;
    }
    if (own == nullptr) return;  // changed by hand
  } else {
    return;  // no level, the newest table's, or a later build's
  }
  // A row that joined since: the slot's section holds it only if somebody wrote it there (every save writes every row). One that stood
  // before it joined is in every section: untouched while it is at its default.
  const bool new_rows_untouched = own == nullptr || std::ranges::all_of(newest.rows, [own, level](const LevelRow& row) {
    float saved = 0.f;
    const Setting* setting = renodx::utils::settings::FindSetting(std::string(row.key));
    return setting == nullptr || std::ranges::find(own->rows, row.key, &LevelRow::key) != own->rows.end()
           || (row.stood && setting->IsUsingDefault())
           || (row.key == CAUSTICS_ROW && level != LEVEL_LOW)  // the player's there: WriteLevel leaves it
           || !reshade::get_config_value(nullptr, renodx::utils::settings::GetCurrentPresetName().c_str(), std::string(row.key).c_str(), saved);
  });
  if (own != nullptr && own != &newest && new_rows_untouched) {
    WriteLevel(b, level);
  } else if (own == &newest || level_state.table == 0.f) {
    renodx::utils::settings::UpdateSettings({{LEVEL_KEY, static_cast<float>(own == &newest ? level : LEVEL_NONE)},
                                             {LEVEL_TABLE_KEY, static_cast<float>(newest.number)}});
  }
}

// A section's method slider ("Method" on every section: its section in its ImGui id, or they are one slider to ImGui).
inline Setting* MethodSlider(const std::string& section, const std::string& tooltip, std::vector<std::string> labels, std::function<int()> current,
                             std::function<void(int)> choose) {
  const std::string label = "Method##" + section;
  return new Setting{
      .value_type = SettingValueType::CUSTOM,
      .label = label,
      .section = section,
      .tooltip = tooltip,
      .on_draw = [label, labels = std::move(labels), current = std::move(current), choose = std::move(choose)] {
        int value = current();
        const int last = static_cast<int>(labels.size()) - 1;
        const bool changed = ImGui::SliderInt(label.c_str(), &value, 0, last, labels[std::clamp(value, 0, last)].c_str(),
                                              ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
        if (changed) choose(value);
        return changed;
      },
  };
}

// A row of the page: the settings with this key, or this button group, or this label; `shown` when the method needs it.
struct Row {
  std::string match;
  std::string section;
  std::function<bool()> shown;
  std::string label = {};
  std::string tooltip = {};
  std::string more_tooltip = {};  // added to its tooltip
  std::function<bool()> enabled = {};
  bool only_some_games = false;  // No such setting is no mistake.
  // A DXR 1.2 row (opacity micromaps, SER, SHaRC): off NVIDIA's GPUs its tooltip says it is untested there.
  bool dxr12 = false;
};

// Moves settings out of `settings`, into the page's order. Returns the place they took.
class Page {
 public:
  explicit Page(std::vector<Setting*>* settings, bool every_row = true) : settings_(settings), every_row_(every_row) {}

  void Add(Setting* setting) { page_.push_back(setting); }

  void Take(const Row& row) {
    bool found = false;
    for (auto entry = settings_->begin(); entry != settings_->end();) {
      Setting* setting = *entry;
      if (setting->key != row.match && setting->group != row.match && !(setting->key.empty() && setting->label == row.match)) {
        ++entry;
        continue;
      }
      found = true;
      place_ = std::min(place_, static_cast<size_t>(entry - settings_->begin()));
      entry = settings_->erase(entry);
      setting->section = row.section;
      if (!row.label.empty()) setting->label = row.label;
      if (!row.tooltip.empty()) setting->tooltip = row.tooltip;
      setting->tooltip += row.more_tooltip;
      // This page's Anti-Aliasing calls it DLSS, with the other upscalers beside it.
      if (const size_t at = setting->tooltip.find("Needs DLAA"); at != std::string::npos) setting->tooltip.replace(at, 10, "Needs an upscaler");
      if (row.enabled) setting->is_enabled = row.enabled;
      setting->is_visible = [shown = row.shown, own = setting->is_visible] { return shown() && (own == nullptr || own()); };
      // The vendor is read at the first present, after the page is made: the tooltip picked where the row is drawn.
      if (row.dxr12) {
        setting->is_visible = [setting, visible = setting->is_visible, nvidia_tooltip = setting->tooltip,
                               other_tooltip = setting->tooltip + "\nExperimental on AMD / Intel: untested."] {
          setting->tooltip = (dlaa_bridge::OnNvidia() ? nvidia_tooltip : other_tooltip);
          return visible();
        };
      }
      page_.push_back(setting);
    }
    if (!found && !row.only_some_games && every_row_) renodx::utils::log::w("[Total War] Graphics page: no setting ", row.match.c_str());
  }

  // A setting the method sliders hold: it stays among the saved ones, not drawn.
  void Keep(const std::string& key) {
    kept_.insert(key);
    for (Setting* setting : *settings_) {
      if (setting->key == key) setting->is_visible = [] { return false; };
    }
  }

  // The page in at the place its first setting had; what stayed in `old_sections` follows under the last section (none is
  // lost if a game adds a setting), empty lines dropped.
  void Finish(const std::vector<std::string>& old_sections, const std::string& last_section) {
    std::vector<Setting*> left;
    std::erase_if(*settings_, [&](Setting* setting) {
      if (kept_.contains(setting->key) || std::ranges::find(old_sections, setting->section) == old_sections.end()) return false;
      if (setting->value_type != SettingValueType::TEXT || !setting->label.empty()) {
        setting->section = last_section;
        left.push_back(setting);
      }
      return true;
    });
    page_.insert(page_.end(), left.begin(), left.end());
    settings_->insert(settings_->begin() + static_cast<ptrdiff_t>(std::min(place_, settings_->size())), page_.begin(), page_.end());
  }

  // Every setting of the finished page outside `section`, the method sliders' too, at its default.
  [[nodiscard]] Values Defaults(const std::string& section) const {
    Values values;
    for (const Setting* setting : *settings_) {
      const bool on_page = std::ranges::find(page_, setting) != page_.end() && setting->section != section;
      if (!setting->key.empty() && (on_page || kept_.contains(setting->key))) values.emplace_back(setting->key, setting->default_value);
    }
    return values;
  }

 private:
  std::vector<Setting*>* settings_;
  bool every_row_;
  std::vector<Setting*> page_;
  std::set<std::string> kept_;
  size_t place_ = SIZE_MAX;
};

// The page's sections, `Graphics 1 of 2`'s for AssignPages.
inline std::vector<std::string> Sections() {
  return {AA_SECTION, SHADOWS_SECTION, AO_SECTION, GI_SECTION, REFLECTIONS_SECTION, RT_SECTION};
}

inline void Apply(std::vector<Setting*>* settings, const Bindings& b) {
  static bool more_aa = false;
  static bool more_ao = false;
  static bool more_shadows = false;
  static bool more_gi = false;
  static bool more_rt = false;
  static Values page_defaults;

  // Rows saved at an old default of this page or lighting_settings.hpp (a preset saves every row, hidden ones too),
  // cleared once in every game under revisions of their own (a game's SettingsRevision counts its own rows): Texture LOD
  // Bias on All Textures off and Auto Thickness off (on since ATN 2026-11-22), then (2) NVIDIA Reflex Off (On since
  // R-2016); where they defaulted to 1 (fog_shadows_defaulted_on), Fog Shadows and Specular Occlusion on in a preset
  // without a ray-traced method (alone they trace or do nothing).
  ClearSavedRows(1, {"AntiAliasingTextureLodBiasTrilinear", "ssao_auto_thickness", "light_bounce_auto_thickness"}, "GraphicsPageRevision");
  ClearSavedRows(2, {"Reflex"}, "GraphicsPageRevision");
  MoveSavedRayReconstruction();
  // 2, on by default: a saved Off is the old default's, since every save writes every row. An Off chosen after this start stays.
  ClearSavedRows(2, {"AntiAliasingRayReconstruction"}, "RayReconstructionRevision", [](const std::string& preset) {
    float saved = 0.f;
    return reshade::get_config_value(nullptr, preset.c_str(), "AntiAliasingRayReconstruction", saved) && saved != 0.f;
  });
  if (b.fog_shadows_defaulted_on) {
    ClearSavedRows(1, {"RayTracedFogShadows", "RayTracedSpecularOcclusion"}, "GraphicsPageFogRevision", [](const std::string& preset) {
      constexpr std::array<const char*, 5> TRACED_METHODS = {"RayTracedSunShadows", "RayTracedAmbientOcclusion", "RayTracedPathAmbient",
                                                             "RayTracedLightBounce", "RayTracedReflections"};
      return std::ranges::any_of(TRACED_METHODS, [&preset](const char* key) {
        float value = 0.f;
        return reshade::get_config_value(nullptr, preset.c_str(), key, value) && value != 0.f;
      });
    });
  }

  // The rays stand in for the game's sun shadow maps, whose casters the flat far soldiers and trees are: on by default
  // where tested (off, they lost their shadows under Ray-Traced Shadows: N4 / NR5 of R-2340a). Where that turns a row's
  // default from off to on, an Off saved under the old default is cleared once. A saved On stays, and so does an Off in a
  // game whose default was on already (SetRaysPresetDefaults) or is the game's to set: the player's choice.
  struct FlatCasterRow {
    const char* key;
    const char* revision_key;
    bool tested;
  };
  const std::array flat_caster_rows = {
      FlatCasterRow{.key = "RayTracedSpriteShadows", .revision_key = "SpriteShadowsRevision", .tested = b.far_cards_tested && b.sprites_tested},
      FlatCasterRow{.key = "RayTracedFarTreeShadows", .revision_key = "FarTreeShadowsRevision", .tested = b.far_cards_tested},
  };
  for (const FlatCasterRow& row : flat_caster_rows) {
    const auto found = std::ranges::find(*settings, row.key, &Setting::key);
    if (!row.tested || found == settings->end() || (*found)->default_value != 0.f) continue;
    (*found)->default_value = 1.f;
    ClearSavedRows(1, {row.key}, row.revision_key, [&row](const std::string& preset) {
      float saved = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), row.key, saved) && saved != 0.f;
    });
  }

  // The default of 1 that was On (revision 1 above) is Every Ray now, an Off stays. A 1 saved from here on is Sun Only.
  if (const auto sprites = std::ranges::find(*settings, "RayTracedSpriteShadows", &Setting::key); b.sprites_every_ray && sprites != settings->end()) {
    Setting* const row = *sprites;
    row->value_type = SettingValueType::INTEGER;
    row->default_value = SPRITES_EVERY_RAY;
    row->labels = {"Off", "Sun Only", "Every Ray"};
    ClearSavedRows(2, {"RayTracedSpriteShadows"}, "SpriteShadowsRevision", [](const std::string& preset) {
      float saved = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedSpriteShadows", saved) && saved == 0.f;
    });
  }

  // Faster Smoke Shadow Build, every game's (shown where Smoke Shadows are installed): placed under Ray-Traced Smoke Shadow Quality below.
  settings->push_back(rt_scene::SmokeFastBuildRow(b.rt, b.aa));
  const auto always = [] { return true; };
  const auto upscaling = [b] { return feature_settings::Upscaling(*b.aa); };
  const auto scale_rows = [b] { return b.has_scale_rows && feature_settings::Upscaling(*b.aa); };
  // A rays' method's name ("Ray-Traced (DXR)"), its "Experimental" in it where they are untested (rays_tested).
  const auto rays_label = [&b](std::string label) {
    if (b.rays_tested) return label;
    if (label.ends_with(')')) {
      label.insert(label.size() - 1, ", Experimental");
    } else {
      label += " (Experimental)";
    }
    return label;
  };
  // A screen-space method's name ("GT-VBAO"), "(Experimental)" after it where they are untested (screen_space_tested).
  const auto screen_space_label = [&b](const std::string& label) { return b.screen_space_tested ? label : label + " (Experimental)"; };
  const auto below_100_rows = [b] { return (b.has_scale_rows || b.upscaling_mode != nullptr) && feature_settings::Upscaling(*b.aa); };
  const auto lod_bias_rows = [b] {
    return (b.has_scale_rows || b.upscaling_mode != nullptr || b.lod_bias_at_game_scale) && feature_settings::Upscaling(*b.aa);
  };
  const auto no_upscaler = [b] { return !feature_settings::Upscaling(*b.aa); };
  const auto dlss = [b] { return b.aa->method == 5.f; };
  const auto reconstructing = [b] { return feature_settings::Reconstructing(*b.aa); };
  // Ray Reconstruction denoises now (feature_settings::Reconstructing): the other denoisers' rows do nothing.
  const auto denoised = [] { return dlaa_bridge::bridge.reconstructing; };
  const auto nvidia = [] { return dlaa_bridge::OnNvidia(); };
  const auto denoiser = [b] { return ray_regeneration::Chosen(b.rt->denoiser, b.rt->denoiser_fsr); };
  const auto frame_generation = [b] { return feature_settings::Upscaling(*b.aa) && b.aa->frame_generation != 0.f; };
  const auto dlss_generation = [frame_generation] { return frame_generation() && dlaa_bridge::FrameGenerationBackend() == dlaa_bridge::FG_BACKEND_DLSS; };
  const auto composing_generation = [frame_generation] { return frame_generation() && dlaa_bridge::FrameGenerationBackend() != dlaa_bridge::FG_BACKEND_FSR; };
  // What takes the HUD's own opacity (dlaa_bridge.hpp `fg_hud_alpha`).
  const auto layered_generation = [frame_generation] { return frame_generation() && dlaa_bridge::FrameGenerationBackend() != dlaa_bridge::FG_BACKEND_XESS; };
  const auto ao_is = [b](int method) { return [b, method] { return AoMethodOf(b) == method; }; };
  const auto shadows_are = [b](int method) { return [b, method] { return ShadowMethodOf(b) == method; }; };
  const auto gi_is = [b](int method) { return [b, method] { return GiMethodOf(b) == method; }; };
  const auto gi_traced = [b] { return GiMethodOf(b) >= GI_RAYS; };
  const auto path_gi = [b] { return GiMethodOf(b) >= GI_PATHS; };
  // Ray Reconstruction as the mapping runs it (DLSS refused: off), as rt_scene::SettingsOf reads it.
  const auto ray_reconstruction = [b] { return feature_settings::AaSettings(*b.aa).ray_reconstruction; };
  // ReSTIR PT has the rows below (rt_scene::SettingsOf): what it takes over is greyed, what it never reads hidden.
  const auto unified_on = [b, ray_reconstruction] {
    return GiMethodOf(b) == GI_UNIFIED && rt_scene::UnifiedOn(*b.rt, AoMethodOf(b) == AO_PATHS && !screen_space_shadows::AmbientNotAsExpected(), ray_reconstruction());
  };
  const auto not_unified = [unified_on] { return !unified_on(); };
  const auto unless_unified = [unified_on](std::function<bool()> shown) {
    return [unified_on, shown = std::move(shown)] { return shown() && !unified_on(); };
  };
  // ReSTIR PT makes the bounced light: in the mode, or in ReSTIR GI's place with NRD (rt_scene::SettingsOf `restir_pt`).
  const auto restir_pt_on = [b, unified_on] { return unified_on() || rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).bounce_pt_full; };
  const auto unless_restir_pt = [restir_pt_on](std::function<bool()> shown) {
    return [restir_pt_on, shown = std::move(shown)] { return shown() && !restir_pt_on(); };
  };
  const auto unless_refused = [](uint32_t refusal, std::function<bool()> shown) {
    return [refusal, shown = std::move(shown)] { return shown() && !dlaa_bridge::CardRefuses(refusal); };
  };
  const std::string part_of_unified = (b.unified ? "\nWith Global Illumination at ReSTIR PT: part of it." : "");
  // frame_history::EffectSteps: the render scale's steps come off these rows' own.
  const std::string finer_at_output = (b.has_scale_rows || b.upscaling_mode != nullptr)
                                          ? "\nBelow 100% render scale with Effects at Output Resolution on, a lower step can run as a higher one."
                                          : "";
  const auto reflections_are = [b](int method) { return [b, method] { return ReflectionMethodOf(b) == method; }; };
  // Fog Shadows only where a fog is hooked (the RT/PT preset can turn the row on where none is).
  const auto ray_traced = [b] {
    return feature_settings::Upscaling(*b.aa)
           && (ShadowMethodOf(b) == SHADOW_RAYS || AoMethodOf(b) >= AO_RAYS || GiMethodOf(b) >= GI_RAYS
               || ReflectionMethodOf(b) == REFLECTION_RAYS || (b.rt->fog_shadows != 0.f && rt_scene::internal::fog_shadows_installed));
  };
  const auto more = [](const bool* open, std::function<bool()> shown) {
    return [open, shown = std::move(shown)] { return *open && shown(); };
  };

  Page page(settings, b.every_row);
  // Why chosen rays do not run: no upscaler, or a graphics card without them.
  const auto add_rays_notes = [&page, b](const std::string& section, const std::function<bool()>& chosen) {
    page.Add(Note("Ray-traced effects need an upscaler (Anti-Aliasing above).", section, WARNING_TINT,
                  [b, chosen] { return chosen() && !feature_settings::Upscaling(*b.aa) && !dlaa_bridge::RaysRefused(); }));
    page.Add(Note(NO_RAYS_NOTE, section, WARNING_TINT, [chosen] { return chosen() && dlaa_bridge::RaysRefused(); }));
    page.Add(Note("Ray tracing is off until the game restarts.", section, WARNING_TINT,
                  [chosen] { return chosen() && dlaa_bridge::RaysOff() && !dlaa_bridge::RaysOffForMemory(); }));
    page.Add(Note("Ray tracing is off until the game restarts. Likely cause: the graphics card's memory is full.", section, WARNING_TINT,
                  [chosen] { return chosen() && dlaa_bridge::RaysOff() && dlaa_bridge::RaysOffForMemory(); }));
    page.Add(Note("Ray tracing could not start. Likely cause: the graphics card's memory is full.", section, WARNING_TINT,
                  [chosen] { return chosen() && !dlaa_bridge::RaysOff() && dlaa_bridge::RaysOffForMemory(); }));
  };
  for (const auto& key : {"ssao_mode", "RayTracedAmbientOcclusion", "RayTracedPathAmbient", "ScreenSpaceShadows", "RayTracedSunShadows",
                          "RayTracedLightBounce", "ssr_hierarchical", "RayTracedReflections"}) {
    page.Keep(key);
  }

  // Anti-aliasing, then the upscalers' parts in the order of the frame: upscaling, denoising, generated frames, latency.
  {
    const std::string& section = AA_SECTION;
    std::vector<std::string> mode_labels;
    for (Setting* setting : *settings) {
      // Hidden (the row below draws it), but the saved value is clamped to these labels at each start.
      if (setting->key == "AntiAliasing") setting->labels = std::vector<std::string>(b.texts->aa_labels.begin(), b.texts->aa_labels.end());
      if (setting->key == "AntiAliasingDlssMode") {
        setting->labels[0] = "Native (100%%)";
        if (b.has_dlss_auto) setting->labels.emplace_back("Auto");
        mode_labels = setting->labels;
      }
      if (setting->key == "AntiAliasingDebugView" && !b.has_scale_rows) setting->labels = {"Off", "Motion Vectors"};
      // NVIDIA's goes by the mode, which only the add-on's own scale rows tell.
      if (setting->key == "AntiAliasingDlaaPreset" && !b.has_scale_rows) setting->labels = {"K", "M", "L"};
    }
    page.Add(Note(FULL_DOWNLOAD_NOTE, section, WARNING_TINT, [] { return !dlaa_bridge::HelperInstalled(); }));
    page.Add(Note(b.texts->in_game_aa_note, section, WARNING_TINT, [] { return true; }));
    // No upscaling mode makes the rays fit into 8 GB: there the rays are what has to go.
    page.Add(Note("The graphics card's memory is full: the frame rate falls. Lower the Upscaling Mode, the ray tracing rows or the game's textures.", section,
                  WARNING_TINT, [ray_traced] { return dlaa_bridge::MemoryShort() && !(ray_traced() && dlaa_bridge::LowMemory()); }));
    page.Add(Note("The graphics card's memory is full: the frame rate falls. Ray tracing needs more than this card has: turn ray tracing rows off.", section,
                  WARNING_TINT, [ray_traced] { return dlaa_bridge::MemoryShort() && ray_traced() && dlaa_bridge::LowMemory(); }));
    page.Take({.match = "AntiAliasing", .section = section, .shown = [] { return false; }});
    // The list without DLSS off NVIDIA's GPUs: the slider's places past it are one lower than the values.
    page.Add(new Setting{
        .value_type = SettingValueType::CUSTOM,
        .label = "Anti-Aliasing",
        .section = section,
        .tooltip = b.texts->aa_tooltip,
        .on_draw = [b] {
          std::vector<int> listed;
          std::ranges::copy_if(b.aa_methods, std::back_inserter(listed), [](int method) { return method != 5 || dlaa_bridge::OnNvidia(); });
          const int last = static_cast<int>(listed.size()) - 1;
          const int method = std::clamp(static_cast<int>(b.aa->method), 0, static_cast<int>(b.texts->aa_labels.size()) - 1);
          int place = std::min(static_cast<int>(std::ranges::lower_bound(listed, method) - listed.begin()), last);
          const bool changed = ImGui::SliderInt("Anti-Aliasing", &place, 0, last, b.texts->aa_labels[listed[place]], ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
          if (changed) renodx::utils::settings::UpdateSettings({{"AntiAliasing", static_cast<float>(listed[place])}});
          return changed;
        },
    });
    // What the helper says it really runs.
    page.Add(new Setting{.value_type = SettingValueType::CUSTOM,
                         .section = section,
                         .on_draw = [b] {
                           if (const std::string refusal = dlaa_bridge::DlssRefusalText(); b.aa->method == 5.f && !refusal.empty()) {
                             ImGui::TextWrapped("%s", refusal.c_str());
                           }
                           if (b.upscaler_status != nullptr) {
                             ImGui::TextWrapped("%s", b.upscaler_status().c_str());
                           } else {
                             // Why nothing runs (no helper, no textures), else what the helper runs (FSR in DLSS's place too).
                             const auto& bridge = dlaa_bridge::bridge;
                             ImGui::TextWrapped("%s", (dlaa_bridge::SaysWhyOff()   ? bridge.status.c_str()
                                                       : dlaa_bridge::Opening()    ? "Opening (first start after an update or a new driver): "
                                                                                     "DLAA and ray tracing come on when it is done."
                                                       : (bridge.shared != nullptr && !anti_aliasing::internal::HelperAnswers())
                                                           ? "Getting ready (a few seconds, up to a minute after a new driver): it comes on when that is done."
                                                       : bridge.shared != nullptr  ? bridge.shared->status
                                                                                   : "Upscaling off"));
                           }
                           return false;
                         },
                         .is_visible = [b] { return (b.upscaler_status != nullptr) ? feature_settings::Upscaling(*b.aa) : b.aa->method >= 5.f; }});
    page.Add(Note("DLSS can't start: it needs GeForce RTX, a current driver and nvngx_dlss.dll. FSR runs instead.", section, WARNING_TINT,
                  // Not for a refused mode, preset or size: a good card can have that too, and the status above says so (DlssRefusalText).
                  [dlss] {
                    const std::shared_lock lock(dlaa_bridge::bridge.dlss_refusal.mutex);
                    return dlss() && dlaa_bridge::bridge.dlss_refusal.refused == dlaa_bridge::DLSS_REFUSED_START;
                  }));
    page.Add(Note("Ray Reconstruction does not run (the line above says why): DLSS runs instead.\n"
                  "If video memory is short, a lower upscaling mode tries it again.",
                  section, WARNING_TINT, [reconstructing] { return reconstructing() && dlaa_bridge::bridge.rr_refused; }));
    // Custom's size. Its key's value changes only when the slider is let go: a new size can make the upscaler start again.
    page.Take({.match = "AntiAliasingRenderScale", .section = section, .shown = [] { return false; }});
    const auto custom_scale = [&](std::function<bool()> shown) {
      return new Setting{
          .value_type = SettingValueType::CUSTOM,
          .label = "Custom Render Scale",
          .section = section,
          .tooltip = "The size the game is drawn at (100%: your resolution), applied when you let go.\n"
                     "Below 33% the upscalers' own modes end.",
          .on_draw = [b] {
            static int percent = 100;
            static bool dragging = false;
            if (!dragging) percent = static_cast<int>(b.aa->render_scale);
            ImGui::SliderInt("Custom Render Scale", &percent, feature_settings::MIN_CUSTOM_SCALE, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
            dragging = ImGui::IsItemActive();
            const bool let_go = ImGui::IsItemDeactivatedAfterEdit();
            if (let_go) {
              renodx::utils::settings::UpdateSettings({{"AntiAliasingRenderScale", static_cast<float>(percent)}});
            }
            return let_go;  // true: saved
          },
          .is_visible = std::move(shown),
      };
    };
    if (b.upscaling_mode != nullptr) {
      const auto mode_shown = [b, upscaling] { return upscaling() && b.upscaling_mode_found(); };
      page.Add(new Setting{
          .key = "UpscalingMode",
          .binding = b.upscaling_mode,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Upscaling Mode",
          .section = section,
          .tooltip = "The size the game draws at; the upscaler brings it up (faster). Works at once.\n"
                     "Game's: the in-game Resolution Scale. The others take over from that slider.",
          .labels = {"Game's", "DLAA (100%%)", "Ultra Quality (77%%)", "Quality (66.7%%)", "Balanced (58%%)", "Performance (50%%)",
                     "Ultra Performance (33.3%%)", "Custom"},
          .is_visible = mode_shown,
      });
      page.Add(custom_scale([b, mode_shown] { return mode_shown() && *b.upscaling_mode == 7.f; }));
    }
    if (b.below_100_detail != nullptr) {
      page.Add(new Setting{
          .key = "AntiAliasingBelow100Detail",
          .binding = b.below_100_detail,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Full Detail Below 100%",
          .section = section,
          .tooltip = "Models and draw distances as at 100% in-game Resolution Scale, from the next load. Off: as the\n"
                     "smaller picture asks for, fewer triangles, faster.",
          .is_visible = upscaling,
      });
    }
    page.Take({.match = "AntiAliasingQuality", .section = section,
               .shown = [b] { return b.aa->method == 1.f || b.aa->method == 2.f || b.aa->method == 3.f; }});
    page.Take({.match = "AntiAliasingTaaStrength", .section = section, .shown = [b] { return b.aa->method == 4.f; }});
    page.Add(new Setting{
        .key = "AntiAliasingTaaMotion",
        .binding = &b.aa->taa_motion,
        .value_type = SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "TAA Motion Vectors",
        .section = section,
        .tooltip = "Camera: only the camera's motion. What moves on its own stays softer.\n"
                   "Objects: soldiers, props, cloth and swaying plants too, as DLSS gets them.\n"
                   "Sharper while they move, heavier on the CPU with many soldiers.",
        .labels = {"Camera", "Objects"},
        .is_visible = [b] { return b.aa->method == 4.f; },
    });
    page.Take({.match = "AntiAliasingSharpening", .section = section, .shown = [b] { return b.aa->method == 3.f || b.aa->method == 4.f; },
               .label = "Sharpening"});
    // Its own row shows it only while FSR runs.
    page.Take({.match = "AntiAliasingFsrSharpening", .section = section, .shown = [] { return true; }});
    if (b.has_dlss_sharpness) {
      page.Add(new Setting{
          .key = "AntiAliasingDlssSharpness",
          .binding = &b.aa->dlss_sharpness,
          .default_value = 0.f,
          .label = "DLSS / XeSS Sharpness (Experimental)",
          .section = section,
          .tooltip = "Sharpens DLSS's or XeSS's image (NVIDIA Image Scaling's sharpening; 0: off).",
          .max = 1.f,
          .format = "%.2f",
          .is_visible = [b] { return anti_aliasing::HostSharpens(feature_settings::AaSettings(*b.aa).method); },
      });
    }
    page.Take({.match = "AntiAliasingDlssMode", .section = section, .shown = [] { return false; }});
    // Auto first [NV: RTX UI Developer Guidelines, "DLSS Super Resolution Options"], whatever its value; a mode NVIDIA has no
    // size for is left out, but one saved before: it still runs, at its share.
    page.Add(new Setting{
        .value_type = SettingValueType::CUSTOM,
        .label = "Upscaling Mode",
        .section = section,
        .tooltip = b.has_dlss_auto ? "Native: the game at your resolution. The others draw it smaller and the upscaler brings it up (faster).\n"
                                     "Auto: NVIDIA's mode for your resolution (Performance at 4K, Quality at 1440p)."
                                   : "Native: the game at your resolution. The others draw it smaller and the upscaler brings it up (faster).",
        .on_draw = [b, mode_labels] {
          const auto mode = static_cast<size_t>(std::clamp(b.aa->dlss_mode, 0.f, static_cast<float>(mode_labels.size() - 1)));
          std::vector<size_t> listed;
          if (mode_labels.size() > feature_settings::AUTO_MODE) listed.push_back(feature_settings::AUTO_MODE);
          for (size_t entry = 0; entry <= feature_settings::CUSTOM_MODE; ++entry) {
            if (entry == mode || feature_settings::OffersMode(*b.aa, entry)) listed.push_back(entry);
          }
          std::string shown = mode_labels[mode];
          if (mode == feature_settings::AUTO_MODE) shown += ": " + mode_labels[feature_settings::DlssMode(*b.aa)];
          int place = static_cast<int>(std::ranges::find(listed, mode) - listed.begin());
          const bool changed = ImGui::SliderInt("Upscaling Mode", &place, 0, static_cast<int>(listed.size()) - 1, shown.c_str(),
                                                ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
          if (changed) renodx::utils::settings::UpdateSettings({{"AntiAliasingDlssMode", static_cast<float>(listed[place])}});
          return changed;
        },
        .is_visible = scale_rows,
    });
    if (b.upscaling_mode == nullptr) {
      page.Add(custom_scale([b, scale_rows] { return scale_rows() && feature_settings::DlssMode(*b.aa) == feature_settings::CUSTOM_MODE; }));
    }
    // Under the upscaling mode it goes with (ATN: players at Ultra Performance never found it at the page's end); the
    // presets leave it, as the rest of this section.
    page.Take({.match = "RayTracingOutputResolution", .section = section, .shown = ray_traced,
               .tooltip = (b.has_scale_rows ? "" : "More rays for every pixel, each from its own spot of it: less noise, finer shadow edges.\nThe cost grows with the rays. "
                                                 "Match Output: as many rays on screen as at 100% in-game Resolution Scale (up to 8 a pixel, 1 at 100%).")});
    // Which effects take them: under More Options (ATN), once it gives more than one ray.
    const auto extra_rays = [b, ray_traced] { return ray_traced() && b.rt->output_rays != 0.f; };
    page.Take({.match = "AntiAliasingDlaaPreset", .section = section, .shown = dlss, .label = "DLSS Preset",
               .tooltip = b.texts->dlss_preset_tooltip});
    if (b.has_dlss_input) {
      page.Add(new Setting{
          .key = "AntiAliasingDlssInput",
          .binding = &b.aa->dlss_input,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "DLSS Input (Experimental)",
          .section = section,
          .tooltip = "Where DLSS runs. Before Tone Mapping: NVIDIA's way. After: on the tone-mapped picture.\n"
                     "Square Root: steadier dark tones than Linear with presets L, M and Ray Reconstruction.",
          .labels = {"Before Tone Mapping", "After, Linear", "After, Square Root"},
          .is_visible = dlss,
      });
    }
    page.Take({.match = "AntiAliasingRayReconstruction", .section = section, .shown = dlss, .label = "DLSS Ray Reconstruction",
               .tooltip = "NVIDIA's denoiser for everything ray-traced: much less noise, heavier than DLSS alone. Rests without ray tracing.\n"
                          "NVIDIA's Default (default): the preset NVIDIA picks. F: always preset F.\n"
                          "Needs nvngx_dlssd.dll next to nvngx_dlss.dll."});
    page.Take({.match = "FrameGeneration", .section = section, .shown = upscaling, .label = "Frame Generation (Experimental)",
               .tooltip = "Frames shown per rendered frame: smoother, with a little more input lag. Best from 60 rendered frames a second.\n"
                          "V-Sync works with it; off: less lag. Needs a windowed or borderless game.\n"
                          "DLSS: 2x on RTX 40 or newer, 3x to 6x and Dynamic on RTX 50. FSR: 2x. XeSS: 2x, up to 4x on Intel Arc.\n"
                          "On RTX 40 Dynamic runs as Auto: 2x, off by itself where the game is faster without.\n"
                          "DLSS's takes about 270 MB of video memory at 1080p, 490 at 1440p, 725 at 4K."});
    page.Add(new Setting{
        .key = "FrameGenerationMethod",
        .binding = &b.aa->frame_backend,
        .value_type = SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Frame Generation Method (Experimental)",
        .section = section,
        .tooltip = "Auto: DLSS on an RTX 40 or newer, XeSS on Intel, else FSR.\n"
                   "FSR (AMD FSR Frame Generation) and XeSS (XeSS-FG) run on any GPU and with any upscaler,\n"
                   "in the game's HDR10, scRGB or SDR.\n"
                   "XeSS needs 40 rendered frames a second, FSR 60 (30 on a Radeon RX 9000 with Windows 11).\n"
                   "FSR: turn V-Sync on, or keep the rendered frames a little under half your screen's rate: on NVIDIA with\n"
                   "Frame Rate Limit, on AMD with Radeon Chill in the game's own profile (Min and Max the same), not for all programs.\n"
                   "DLSS needs NVIDIA. Needs their files next to renodx-tw-dlaa64.exe.",
        .labels = {"Auto", "DLSS", "FSR", "XeSS"},
        .is_visible = frame_generation,
    });
    // What the helper says it really did (its line of every 30 presents: frames generated, or why none). This is drawn in ReShade's
    // menu, and under it frame generation pauses (frame_generation.hpp overlay_open): the line is of before the menu opened, and
    // said so (ATN: the number only followed the row after the menu was closed and opened again). Then what the backend
    // presents at most here, where the row asks for more.
    page.Add(new Setting{.value_type = SettingValueType::CUSTOM,
                         .section = section,
                         .on_draw = [b] {
                           ImGui::PushStyleColor(ImGuiCol_Text, renodx::utils::settings::ImVec4FromHex(NOTICE_TINT));
                           ImGui::TextWrapped("Frame generation pauses while this menu is open. A new choice applies when it closes.");
                           ImGui::PopStyleColor();
                           std::string status = dlaa_bridge::FrameGenerationStatus();
                           constexpr std::string_view PREFIX = "Frame generation: ";
                           if (status.starts_with(PREFIX)) status.erase(0, PREFIX.size());
                           if (!status.empty()) ImGui::TextWrapped("Before it opened: %s", status.c_str());
                           const uint32_t most = (dlaa_bridge::FrameGenerationPresented() >> 8) & 0xFFu;
                           const int row = static_cast<int>(b.aa->frame_generation);
                           // Dynamic is DLSS's alone: the others run it as their most.
                           const bool dynamic_as_most = row >= 6 && dlaa_bridge::FrameGenerationBackend() != dlaa_bridge::FG_BACKEND_DLSS;
                           if (!dlaa_bridge::FrameGenerationFailed() && most >= 2u && (dynamic_as_most || (row < 6 && row + 1 > static_cast<int>(most)))) {
                             const std::string asked = (row >= 6) ? std::string("Dynamic") : std::format("{}x", row + 1);
                             ImGui::TextWrapped("%s presents %u frames per rendered frame at most on this system: %s runs as %ux.",
                                                dlaa_bridge::FG_BACKEND_NAMES[std::min<uint32_t>(dlaa_bridge::FrameGenerationBackend(), 2u)], most, asked.c_str(), most);
                           } else if (row >= 6 && ((dlaa_bridge::FrameGenerationPresented() >> 17) & 1u) != 0u) {
                             ImGui::TextWrapped("This card has no Dynamic: it runs as Auto (2x, off by itself where the game is faster without).");
                           }
                           return false;
                         },
                         .is_visible = frame_generation});
    page.Take({.match = "Reflex", .section = section, .shown = nvidia});
    if (b.anti_lag != nullptr) {
      page.Add(new Setting{
          .key = "AntiLag2",
          .binding = b.anti_lag,
          .value_type = SettingValueType::BOOLEAN,
          // Off: it has never run on a real Radeon. Once one has played it, it may go on, as in AMD's own sample where the driver takes it
          // (FidelityFX SDK 2.4.0 Cauldron2 device_dx12.cpp:281-288).
          .default_value = 0.f,
          .label = "AMD Anti-Lag 2 (Experimental)",
          .section = section,
          .tooltip = "Less input lag on Radeon RX 5000 and newer, with any anti-aliasing: each frame starts only as the\n"
                     "graphics card needs it. Rests while Frame Generation runs.",
          .labels = {"Off", "On"},
          .is_visible = anti_lag::Available,
      });
    }
    page.Take({.match = "FrameGenerationFrameLimit", .section = section,
               // ReShade's menu pauses frame generation, so Paces() alone is true here with FSR's too, which holds no limit in play.
               .shown = [nvidia, frame_generation] { return nvidia() || dlaa_bridge::FrameGenerationBackend() == dlaa_bridge::FG_BACKEND_XESS
                                                         || (anti_lag::Paces() && (!frame_generation() || dlaa_bridge::FrameGenerationFailed())); },
               .tooltip = "Caps the rendered frame rate with NVIDIA Reflex, AMD Anti-Lag 2 or Intel's XeLL (frame generation multiplies it).\n"
                          "A cap the game always reaches keeps the frame rate steady: less VRR flicker on OLED displays.\n"
                          "With XeSS's Frame Generation or DLSS's Dynamic: the frame rate shown, generated frames included.\n"
                          "0: off. The lowest cap is 20."});
    page.Take({.match = "SharperGround", .section = section, .shown = always, .only_some_games = true});
    const auto cmaa = [b] { return b.aa->method == 2.f; };
    page.Add(MoreOptions(section, &more_aa, [b] { return feature_settings::Upscaling(*b.aa) || b.aa->method == 2.f; }));
    const auto more_rays = more(&more_aa, extra_rays);
    // Rays a Pixel: no row where its number is never read (rt_scene::SettingsOf): the paths bring the sky, or ReSTIR PT takes its one path.
    const auto rays_settings = [b] { return rt_scene::SettingsOf(*b.rt, *b.aa, *b.light_bounce_strength); };
    page.Take({.match = "RayTracingRaysShadows", .section = section, .shown = more_rays, .tooltip = b.texts->rays_a_pixel_shadows_tooltip});
    page.Take({.match = "RayTracingRaysAmbient", .section = section,
               .shown = more(&more_aa, [extra_rays, rays_settings] { return extra_rays() && rays_settings().ambient_occlusion; })});
    // Also with the reflections off: the occlusion of the screen's own reflections takes this number too (`reflection_samples`).
    page.Take({.match = "RayTracingRaysReflections", .section = section,
               .shown = more(&more_aa, [b, extra_rays, rays_settings] { return b.has_reflections && extra_rays() && !rays_settings().reflections_unified; })});
    page.Take({.match = "RayTracingRaysPaths", .section = section,
               .shown = more(&more_aa, [extra_rays, rays_settings, restir_pt_on] { return extra_rays() && rays_settings().light_bounce && !restir_pt_on(); }),
               .tooltip = b.texts->rays_a_pixel_paths_tooltip});
    page.Take({.match = "AntiAliasingExtraSharpness", .section = section, .shown = more(&more_aa, cmaa), .label = "Extra Sharpness"});
    page.Take({.match = "AntiAliasingTextureLodBias", .section = section, .shown = more(&more_aa, lod_bias_rows),
               .tooltip = "How sharp textures are while the upscaler runs. Matched: as sharp as at your display's resolution\n"
                          "without it. Sharper: one step more, NVIDIA's advice. Sharpest: two (more detail, can shimmer).\n"
                          "With XeSS, Matched and Sharper are the same (Intel's advice).",
               // The row's own check reads the upscaler's render scale, which stays 100% while the game owns its scale.
               .enabled = (b.lod_bias_at_game_scale ? std::function<bool()>(upscaling) : std::function<bool()>())});
    if (b.lod_bias_trilinear != nullptr) {
      page.Add(new Setting{
          .key = "AntiAliasingTextureLodBiasTrilinear",
          .binding = b.lod_bias_trilinear,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Texture LOD Bias on All Textures",
          .section = section,
          .tooltip = "Texture LOD Bias also on the textures the game filters without anisotropy (terrain, buildings).\n"
                     "Off: those stay blurrier while the upscaler renders below 100%.",
          .is_visible = more(&more_aa, lod_bias_rows),
      });
    }
    page.Take({.match = "AntiAliasingEffectsAtOutput", .section = section, .shown = more(&more_aa, below_100_rows), .label = "Effects at Output Resolution",
               .tooltip = b.texts->effects_at_output_tooltip});
    page.Take({.match = "AntiAliasingObjectMotion", .section = section,
               .shown = more(&more_aa, [b] { return (b.has_scale_rows || b.has_object_motion) && feature_settings::Upscaling(*b.aa); }),
               .tooltip = b.texts->object_motion_tooltip});
    if (b.water_motion != nullptr) {
      page.Add(new Setting{
          .key = "AntiAliasingWaterMotion",
          .binding = b.water_motion,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Water Motion (Experimental)",
          .section = section,
          .tooltip = "Water tells the upscaler how the camera moves it, at its own depth instead of the riverbed's.",
          .is_visible = more(&more_aa, upscaling),
      });
    }
    if (b.motion_in_draw != nullptr) {
      page.Add(new Setting{
          .key = "AntiAliasingMotionInDraw",
          .binding = b.motion_in_draw,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Object Motion in the Game's Draws (Experimental)",
          .section = section,
          .tooltip = "Soldiers, plants, props and cloth give their motion as the game draws them, not drawn a second time.\n"
                     "Faster with many soldiers. Applies after a restart.",
          .is_global = true,
          .is_visible = more(&more_aa, upscaling),
      });
    }
    if (b.fetch_soldier_vertices != nullptr) {
      auto* setting = new Setting{
          .key = "FastSoldierVertices",
          .binding = b.fetch_soldier_vertices,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Fast Soldier Vertices",
          .section = section,
      };
      // The vendor is read at the first present, after the page is made.
      setting->is_visible = [setting, shown = more(&more_aa, upscaling)] {
        setting->tooltip = (dlaa_bridge::OnNvidia() ? "Reads soldier vertices the way NVIDIA's own renderer does.\n+ Faster in big battles, same picture."
                            : vertex_fetch::numbers_by_order.load(std::memory_order_relaxed)
                                ? "Reads soldier vertices the way NVIDIA's own renderer does.\nNVIDIA cards only for now.\nSoldier motion here: a triangle list made for RX 5000 cards."
                                : "Reads soldier vertices the way NVIDIA's own renderer does.\nNVIDIA cards only for now.\nSoldier motion here: the card's own triangle numbers.");
        return shown();
      };
      page.Add(setting);
    }
    if (b.motion_precision != nullptr) {
      page.Add(new Setting{
          .key = "AntiAliasingMotionPrecision",
          .binding = b.motion_precision,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Motion Vector Precision",
          .section = section,
          .tooltip = "32-bit: more precise for fast motion; uses more video memory at 4K.\n"
                     "16-bit: less video memory; fast motion is a little less precise.",
          .labels = {"32-bit", "16-bit"},
          // DLSS alone: FSR and XeSS take 16-bit motion (anti_aliasing.hpp MotionFormatsFor).
          .is_visible = more(&more_aa, dlss),
      });
    }
    if (b.scale_fix_gi_shadow != nullptr) {
      page.Add(new Setting{
          .key = "ScaleFixGiShadowBlur",
          .binding = b.scale_fix_gi_shadow,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "GI and Shadow Blur at Scale",
          .section = section,
          .tooltip = "Below 100% render scale: the game's GI and shadow blur use the right depth.",
          .is_visible = more(&more_aa, upscaling),
      });
    }
    page.Take({.match = "FrameGenerationHudRecomposition", .section = section, .shown = more(&more_aa, composing_generation)});
    page.Take({.match = "FrameGenerationHudRecompositionXess", .section = section, .shown = more(&more_aa, composing_generation)});
    if (b.hud_layer != nullptr) {
      // FSR takes the HUD as its own picture, without HUD Recomposition (feature_settings.hpp AaSettings `.hud_layer`).
      const auto takes_hud_layer = [b] { return b.aa->hud_recomposition != 0.f || dlaa_bridge::FrameGenerationBackend() == dlaa_bridge::FG_BACKEND_FSR; };
      page.Add(new Setting{
          .key = "FrameGenerationHudLayer",
          .binding = b.hud_layer,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Smooth Battle Behind HUD (Experimental)",
          .section = section,
          .tooltip = "Keeps text and icons on see-through panels sharper in the generated frames, and the battle around them cleaner.\n"
                     "With DLSS (HUD Recomposition on; NVIDIA's presets A and C have none) or FSR Frame Generation.",
          .labels = {"Off", "On"},
          .is_enabled = takes_hud_layer,
          .is_visible = more(&more_aa, layered_generation),
      });
      page.Add(new Setting{
          .key = "FrameGenerationHudLayerOpacity",
          .binding = &b.aa->hud_layer_opacity,
          .value_type = SettingValueType::INTEGER,
          .default_value = 1.f,
          .label = "See-Through Panels",
          .section = section,
          .tooltip = "For Smooth Battle Behind HUD: how see-through a panel counts.\n"
                     "Game's Value: as the game blends the panel. In HDR, most panels without text get worse.\n"
                     "HDR-Matched: worked out for the HDR picture, as NVIDIA's guide asks. Cleaner; plain strong blue or red panels can get a "
                     "little worse in some scenes.",
          .labels = {"Game's Value", "HDR-Matched"},
          .is_enabled = [b, takes_hud_layer] { return takes_hud_layer() && b.aa->hud_layer != 0.f; },
          .is_visible = more(&more_aa, layered_generation),
      });
    }
    page.Take({.match = "FrameGenerationPreset", .section = section, .shown = more(&more_aa, dlss_generation)});
    page.Keep("RayReconstructionBeforeToneMap");
    page.Take({.match = "AntiAliasingReflectionDistanceHint", .section = section, .shown = more(&more_aa, reconstructing), .only_some_games = true});
    // With Ray Reconstruction, or by a row's own condition (WH3's FSR Reactive Particles).
    for (Setting* setting : b.rr_inputs) {
      setting->section = section;
      setting->is_visible = more(&more_aa, (setting->is_visible != nullptr ? setting->is_visible
                                                                            : reconstructing));
      page.Add(setting);
    }
    page.Take({.match = "AntiAliasingDebugView", .section = section, .shown = more(&more_aa, upscaling), .label = "Upscaling Debug View",
               .tooltip = (b.has_scale_rows ? "Motion Vectors: the motion the upscaler gets (colour: direction, brighter: faster).\n"
                                              "Object Motion: the soldiers', props' and cloth's own (grey: still, yellow: drawn twice, red: hidden).\n"
                                              "No Camera Motion: the upscaler gets the objects' motion alone.\n"
                                              "Warp Error: where last frame, moved along the motion, misses this one (orange)."
                                            : "Motion Vectors: the motion the upscaler gets (colour: direction, brighter: faster).")});
    page.Take({.match = "FrameGenerationDebugView", .section = section, .shown = more(&more_aa, dlss_generation)});
    page.Add(EmptyLine(section));
  }

  // Shadows.
  {
    const std::string& section = SHADOWS_SECTION;
    const auto screen = shadows_are(SHADOW_SCREEN);
    const auto rays = shadows_are(SHADOW_RAYS);
    // ATN's presets: every setting of the page but Anti-Aliasing and the upscalers', at its default but for theirs (Page::Defaults).
    const auto preset_button = [&section](const std::string& label, const std::string& tooltip, const Values& changes) {
      return new Setting{
          .value_type = SettingValueType::BUTTON,
          .label = label,
          .section = section,
          .group = "page-presets",
          .tooltip = tooltip,
          .tint = TITLE_TINT,
          .on_change = [changes] {
            renodx::utils::settings::UpdateSettings(page_defaults);
            renodx::utils::settings::UpdateSettings(changes);
          },
      };
    };
    // The level a button leaves (RT/PT Quality), and the row of High's that stands in Anti-Aliasing, which the page's defaults leave out.
    const auto with_level = [b](Setting* button, int level) {
      if (b.quality_levels) {
        button->on_change = [apply = button->on_change, level] {
          apply();
          Values values = {{LEVEL_KEY, static_cast<float>(level)}, {LEVEL_TABLE_KEY, static_cast<float>(LEVEL_TABLES.front().number)}};
          if (level == LEVEL_HIGH) {
            values.emplace_back("AntiAliasingEffectsAtOutput", 1.f);
          }
          renodx::utils::settings::UpdateSettings(values);
        };
      }
      return button;
    };
    page.Add(with_level(preset_button("Reset", b.texts->reset_tooltip,
                                      {{"ssao_mode", 0.f}, {"ssr_hierarchical", 0.f}, {"WaterClarity", 1.f}, {"WaterCaustics", 0.f}}),
                        LEVEL_NONE));
    Values no_rays_values = {{"ScreenSpaceShadows", 1.f}, {"ScreenSpaceShadowsLength", 3.f}, {"light_bounce_strength", 1.f}};
    // Untested there, GT-VBAO's row defaults to the game's AO: this button turns it on all the same.
    if (!b.screen_space_tested && b.has_gtvbao) {
      no_rays_values.emplace_back("ssao_mode", 1.f);
    }
    page.Add(with_level(preset_button("No RT/PT (Recommended)", b.texts->no_rays_tooltip, no_rays_values), LEVEL_NONE));
    Values rays_values = RAYS_PRESET;
    // No paths for the sky's light here: ray-traced AO, over the game's.
    if (!b.has_path_ambient || !b.path_ambient_tested) rays_values.insert(rays_values.end(), {{"RayTracedPathAmbient", 0.f}, {"RayTracedAmbientOcclusion", 1.f}, {"ssao_mode", 0.f}});
    // Without the add-on's GT-VBAO gate (ChooseAo's Path-Traced): GT-VBAO goes off with the paths, else it ran hidden under them.
    if (!b.rays_replace_ao) rays_values.emplace_back("ssao_mode", 0.f);
    // Without Global Illumination nothing of it to turn on.
    if (!b.has_gi) std::erase_if(rays_values, [](const Values::value_type& preset) { return preset.first == "RayTracedLightBounce"; });
    if (!b.has_fog_shadows) std::erase_if(rays_values, [](const Values::value_type& preset) { return preset.first == "RayTracedFogShadows"; });
    if (b.rays_preset_as_attila) {
      rays_values.insert(rays_values.end(), {{"ScreenSpaceShadowsFoliage", FOLIAGE_LIGHT_DEFAULT},
                                             {"SmokeShadowMapStrength", SMOKE_MAP_DEFAULT},
                                             {"RayTracedUnitsOutOfView", 1.f}});
    } else {
      std::erase_if(rays_values, [smoke = b.smoke_shadows_tested, caustics = b.water_caustics_tested, cards = b.far_cards_tested,
                                  sprites = b.sprites_tested, banners = b.banner_light_tested](const Values::value_type& preset) {
        const auto& [key, value] = preset;
        return (key == "RayTracedSmokeShadows" && !smoke) || (key == "WaterCaustics" && !caustics)
               || (key == "RayTracedSpriteShadows" && !(cards && sprites)) || (key == "RayTracedFarTreeShadows" && !cards)
               || (key == "RayTracedBannerLight" && !banners);
      });
    }
    for (auto& [key, value] : rays_values) {
      if (key == "WaterCaustics") value = b.water_caustics_preset;
      if (key == "RayTracedSpriteShadows" && b.sprites_every_ray) value = SPRITES_EVERY_RAY;
    }
    auto* rays_preset = preset_button("RT/PT", b.texts->rays_tooltip, rays_values);
    // Ray Reconstruction where the player had it off: the presets leave the rest of the upscaler alone, and without it the rays
    // have only the built-in denoisers (ATN 2026-11-01: grass shadows flickering when moving). 1: the row's default. It follows the
    // GPU, not the method: RT/PT pressed under TAA with DLSS chosen later keeps it; it does nothing off DLSS (AaSettings).
    rays_preset->on_change = [apply = rays_preset->on_change, b, nvidia] {
      apply();
      if (nvidia() && b.aa->ray_reconstruction == 0.f) renodx::utils::settings::UpdateSettings({{"AntiAliasingRayReconstruction", 1.f}});
    };
    page.Add(with_level(rays_preset, LEVEL_HIGH));
    if (b.quality_levels) {
      level_state.page = b;
      auto* chosen = new Setting{
          .key = LEVEL_KEY,
          .binding = &level_state.chosen,
          .value_type = SettingValueType::INTEGER,
          .default_value = LEVEL_NONE,
          .label = "RT/PT Quality",
          .section = section,
          .max = LEVEL_ULTRA,
      };
      // Never drawn: a test script's word (test_hooks.hpp RENODX_TW_SET) presses a level as the row below does.
      chosen->on_change = [chosen, b] {
        if (const int level = static_cast<int>(chosen->GetValue()); level >= LEVEL_LOW && level <= LEVEL_ULTRA) WriteLevel(b, level);
      };
      settings->push_back(chosen);
      settings->push_back(new Setting{
          .key = LEVEL_TABLE_KEY,
          .binding = &level_state.table,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "RT/PT Quality's Table",
          .section = section,
          .max = 9999.f,
      });
      settings->push_back(new Setting{
          .key = LEVEL_REFLECTIONS_KEY,
          .binding = &level_state.took_reflections,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "RT/PT Quality's Reflections",
          .section = section,
          .max = 1.f,
      });
      settings->push_back(new Setting{
          .key = LEVEL_CAUSTICS_KEY,
          .binding = &level_state.took_caustics,
          .default_value = 0.f,
          .label = "RT/PT Quality's Water Caustics",
          .section = section,
          .max = 2.f,  // Water Caustics' own
      });
      page.Keep(LEVEL_KEY);
      page.Keep(LEVEL_TABLE_KEY);
      page.Keep(LEVEL_REFLECTIONS_KEY);
      page.Keep(LEVEL_CAUSTICS_KEY);
      // Its places are made at each draw: the offered levels, the one in use, and Custom only while it is so. At a Low that took the
      // reflections it stays live with nothing left that is ray-traced: the way back to them.
      const auto live = [ray_traced] { return ray_traced() || level_state.took_reflections != 0.f; };
      static constexpr std::array<const char*, 5> NAMES = {"Custom", "Low", "Medium", "High", "Ultra"};
      auto* quality = new Setting{
          .value_type = SettingValueType::CUSTOM,
          .label = "RT/PT Quality",
          .section = section,
          .is_enabled = live,
          .on_draw = [b, live, places = std::vector<int>(), held = false]() mutable {
            std::vector<int> offered = OfferedLevels(b);
            const int current = CurrentLevel(b, offered);
            // The places stay while the slider is held: ImGui sets it from the mouse at every draw, and in a list made anew (Custom, its
            // last place, ended by the click; the rows changed by something else) the same spot would be another level.
            if (!held) {
              places = std::move(offered);
              if (current == LEVEL_NONE) {
                places.push_back(LEVEL_NONE);
              } else if (std::ranges::find(places, current) == places.end()) {
                places.insert(std::ranges::upper_bound(places, current), current);
              }
            }
            // Not among the held places: one past the last, drawn at the end.
            int place = static_cast<int>(std::ranges::find(places, current) - places.begin());
            const bool changed = ImGui::SliderInt("RT/PT Quality", &place, 0, static_cast<int>(places.size()) - 1, live() ? NAMES[current] : "Off",
                                                  ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
            held = ImGui::IsItemActive();
            if (!changed || places[place] == LEVEL_NONE) return false;
            WriteLevel(b, places[place]);
            return true;
          },
      };
      quality->is_visible = [quality, live] {
        // The pairing with DLSS's modes: [NV: dxvk-remix rtx_dlss.cpp:102-134].
        quality->tooltip = (live() ? "How much ray tracing costs and shows. High: the RT/PT button.\n"
                                     "Low: for slower cards: reflections from the screen, one light bounce less, no Water Caustics;\n"
                                     "without Ray Reconstruction coarser bounced light too.\n"
                                     "RTX Remix pairs it with Performance at 1080p and Ultra Performance above.\n"
                                     "Medium: close to High, bounced light follows changes a little later.\n"
                                     "Ultra: one more light bounce, slower.\n"
                                     "Your upscaler stays as it is. NVIDIA: turns Ray Reconstruction on."
                                   : "Turn ray tracing on first: RT/PT above.");
        return true;
      };
      page.Add(quality);
      // RTX Remix's level for this card [NV: dxvk-remix rtx_gpu_profile.cpp:176-235], the helper's word that Smoke Light's Auto takes too.
      // [OURS OP-434: hers is written at her first start; here nothing is ray-traced then, and RT/PT is High: a button.]
      static_assert(dlaa_bridge::RT_VOLUME_AUTO == uint32_t{LEVEL_NONE} && dlaa_bridge::RT_VOLUME_LOW == uint32_t{LEVEL_LOW}
                        && dlaa_bridge::RT_VOLUME_MEDIUM == uint32_t{LEVEL_MEDIUM} && dlaa_bridge::RT_VOLUME_HIGH == uint32_t{LEVEL_HIGH}
                        && dlaa_bridge::RT_VOLUME_ULTRA == uint32_t{LEVEL_ULTRA},
                    "the helper's word is a level");
      // LEVEL_NONE: not known yet, or nothing is ray-traced.
      const auto card_level = [live] {
        const auto* shared = dlaa_bridge::bridge.shared;
        const uint32_t found = ((live() && shared != nullptr) ? shared->rt_volume_auto : dlaa_bridge::RT_VOLUME_AUTO);
        return (found <= dlaa_bridge::RT_VOLUME_ULTRA) ? static_cast<int>(found) : LEVEL_NONE;
      };
      auto* automatic = new Setting{
          .value_type = SettingValueType::BUTTON,
          .label = "Auto RT/PT Quality",
          .section = section,
          .is_enabled = [card_level] { return card_level() != LEVEL_NONE; },
          .on_change = [b, card_level] {
            if (const int level = card_level(); level != LEVEL_NONE) {
              WriteLevel(b, level);
            }
          },
      };
      automatic->is_visible = [automatic, card_level] {
        const int level = card_level();
        automatic->tooltip = (level != LEVEL_NONE ? std::string("Sets the level RTX Remix picks for a card like yours: ") + NAMES[level] + "."
                                                  : "Known a moment after ray tracing has started.");
        return true;
      };
      page.Add(automatic);
    }
    // The slider's places: the methods this game has, in ShadowMethod's order.
    std::vector<int> shadow_methods = {SHADOW_GAME};
    if (b.has_screen_space_shadows) shadow_methods.push_back(SHADOW_SCREEN);
    shadow_methods.push_back(SHADOW_RAYS);
    const std::array<std::string, 3> shadow_labels = {"Game's Shadow Maps", screen_space_label("Bend Screen-Space"), rays_label("Ray-Traced (DXR)")};
    std::vector<std::string> shadow_places;
    for (const int method : shadow_methods) shadow_places.push_back(shadow_labels[method]);
    page.Add(MethodSlider(section, b.texts->shadow_tooltip, std::move(shadow_places),
                          [b, shadow_methods] {
                            return static_cast<int>(std::ranges::find(shadow_methods, ShadowMethodOf(b)) - shadow_methods.begin())
                                   % static_cast<int>(shadow_methods.size());
                          },
                          [shadow_methods](int place) { ChooseShadows(shadow_methods[place]); }));
    add_rays_notes(section, [b] { return ShadowMethodOf(b) == SHADOW_RAYS; });
    // The game's shadow maps' size and the UI 4K mod's lock on it (Graphics 2 of 2's before v120): Bend's shadows draw over
    // the game's maps too, and so do the rays where they multiply them (always, or with Rays Replace Shadow Maps off). The maps
    // also stay where Ray-Traced is chosen and no ray can run (no upscaler, the card, the game's MSAA). Of Bend's rows only
    // Length on the page, the rest and the smoke's shadows without rays under More Options (ATN).
    const auto game_maps = [b] {
      return !rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).sun_shadows || b.rays_multiply_maps || (b.rays_replace_maps != nullptr && *b.rays_replace_maps == 0.f);
    };
    page.Take({.match = "GraphicsSteadyShadowMaps", .section = section, .shown = game_maps, .only_some_games = true});
    page.Take({.match = "GraphicsShadowMapSize", .section = section, .shown = game_maps, .only_some_games = true});
    page.Take({.match = "UI 4K Mod Compatibility", .section = section, .shown = game_maps, .only_some_games = true});
    page.Take({.match = "ScreenSpaceShadowsLength", .section = section, .shown = screen});
    page.Take({.match = "RayTracedShadowSoftness", .section = section, .shown = rays, .label = "Softness"});
    if (b.rays_hit_materials == nullptr) {
      page.Take({.match = "RayTracedLeafLight", .section = section, .shown = rays});
    }
    // With this page's strength: not every host gives AppendSettings one, and at a Light Bounce of 0 % no path runs.
    const auto settings_now = [b] {
      return rt_scene::SettingsOf(*b.rt, *b.aa, (b.light_bounce_strength != nullptr) ? *b.light_bounce_strength : 1.f);
    };
    page.Take({.match = "RayTracedColouredShadows", .section = section, .shown = rays, .tooltip = b.texts->coloured_shadows_tooltip,
               .enabled = [b, settings_now] {
                 return feature_settings::Upscaling(*b.aa) && b.rt->sun_shadows != 0.f && !settings_now().path_tracing;
               }});
    page.Take({.match = "RayTracedSmokeShadows", .section = section, .shown = rays,
               .label = b.smoke_shadows_tested ? "Smoke Shadows" : "Smoke Shadows (Experimental)"});
    page.Add(MoreOptions(section, &more_shadows, [b] { return ShadowMethodOf(b) != SHADOW_GAME || b.smoke_strength != nullptr; }));
    const auto more_screen = more(&more_shadows, screen);
    page.Take({.match = "ScreenSpaceShadowsSoftness", .section = section, .shown = more_screen});
    page.Take({.match = "ScreenSpaceShadowsThickness", .section = section, .shown = more_screen});
    if (b.has_foliage_light) {
      page.Add(new Setting{
          .key = "ScreenSpaceShadowsFoliage",
          .binding = &b.sss->foliage_light,
          .default_value = b.foliage_light_tested ? FOLIAGE_LIGHT_DEFAULT : 0.f,
          .label = b.foliage_light_tested ? "Light Through Foliage" : "Light Through Foliage (Experimental)",
          .section = section,
          .tooltip = "How much sun comes through the shadows grass and leaves cast: they are thin. Walls and soldiers\n"
                     "keep their full shadows, on foliage too. 0: as dark as any other shadow.",
          .min = 0.f,
          .max = 1.f,
          .format = "%.2f",
          .is_visible = more_screen,
      });
    }
    for (const auto* key : {"ScreenSpaceShadowsDistanceSoftness",
#if !defined(RENODX_TW_TRACED_GI_FORM)
                            "ScreenSpaceShadowsBannerLight", "ScreenSpaceShadowsColoured", "ScreenSpaceShadowsMirrorEdges",
#endif
                            "ScreenSpaceShadowsTorches", "ScreenSpaceShadowsTorchRange", "ScreenSpaceShadowsResolution", "ScreenSpaceShadowsContrast",
                            "ScreenSpaceShadowsHardSamples", "ScreenSpaceShadowsFadeSamples", "ScreenSpaceShadowsEdgeThreshold",
                            "ScreenSpaceShadowsIgnoreEdges", "ScreenSpaceShadowsPrecisionOffset", "ScreenSpaceShadowsAlongRay",
                            "ScreenSpaceShadowsPrecise", "ScreenSpaceShadowsDebugView"}) {
      page.Take({.match = key, .section = section, .shown = more_screen});
    }
    if (b.smoke_strength != nullptr) {
      const auto more_no_rays = more(&more_shadows, [b] { return ShadowMethodOf(b) != SHADOW_RAYS; });
      const auto more_ray_map = more(&more_shadows, [b, rays] { return rays() && b.rt->smoke_shadows != 0.f && b.rt->smoke_quality == 0.f; });
      page.Add(new Setting{
          .key = "SmokeShadowMapStrength",
          .binding = b.smoke_strength,
          .default_value = b.smoke_map_tested ? SMOKE_MAP_DEFAULT : 0.f,
          .label = b.smoke_map_tested ? "Smoke Shadows" : "Smoke Shadows (Experimental)",
          .section = section,
          .tooltip = "Smoke and dust dim the sun on what lies below them. No rays, any GPU. Needs in-game shadows on.\n0: off.",
          .min = 0.f,
          .max = 2.f,
          .format = "%.2f",
          .is_visible = more_no_rays,
      });
      page.Add(new Setting{
          .key = "SmokeShadowMapQuality",
          .binding = b.smoke_quality,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Smoke Shadow Map Quality",
          .section = section,
          .tooltip = "How fine the smoke's shadows are. Low, High and Ultra use 70, 270 and 540 MB of graphics memory.\n"
                     "Auto: Low with 8 GB or less, else High.\n"
                     "Low saves memory; it is hardly faster than High.",
          .labels = {"Auto", "Low", "High", "Ultra"},
          // Under rays the map is Ray-Traced Smoke Shadow Quality's first step (rt_scene.hpp SmokeMapStrength), of this size too.
          .is_visible = [b, more_no_rays, more_ray_map] { return more_ray_map() || (more_no_rays() && *b.smoke_strength > 0.f); },
      });
    }
    const auto more_rays = more(&more_shadows, rays);
    const auto more_lights = [b, more_rays] { return more_rays() && b.rt->local_lights != 0.f; };
    // ReSTIR PT lights the torches whatever Shadows says (rt_scene::SettingsOf local_lights): the rows of their look act then too.
    const auto rays_or_unified = [rays, unified_on] { return rays() || unified_on(); };
    const auto more_torches = more(&more_shadows, [b, rays, unified_on] { return (rays() && b.rt->local_lights != 0.f) || unified_on(); });
    const auto torches_work = [b, rays_or_unified] { return feature_settings::Upscaling(*b.aa) && rays_or_unified(); };
    const auto torch_di_on = [b, unified_on] { return b.rt->torch_di != 0.f || unified_on(); };
    page.Take({.match = "RayTracedSmokeQuality", .section = section, .shown = more_rays});
    page.Take({.match = "RayTracedSmokeFastBuild", .section = section, .shown = more_rays});
    page.Take({.match = "RayTracedPointLightShadows", .section = section, .shown = more_rays, .only_some_games = true});
    page.Take({.match = "RayTracedParticleLightShadows", .section = section, .shown = more_lights, .only_some_games = true});
#if defined(RT_LIGHT_LIST)
    // Who reads the torches' size without Path-Traced Torch Light (the helper's light_size): a path that meets a torch, the fog's march.
    const auto torch_size_read = [settings_now] {
      const rt_scene::Settings settings = settings_now();
      return (settings.path_tracing && settings.path_torch_light) || rt_scene::internal::MarchesTorches(settings);
    };
    page.Take({.match = "RayTracedLightSoftness", .section = section, .shown = more_torches,
               .enabled = [torches_work, torch_di_on, torch_size_read] { return torches_work() && (torch_di_on() || torch_size_read()); }});
#else
    page.Take({.match = "RayTracedLightSoftness", .section = section, .shown = more_torches, .enabled = torches_work});
    // Path-Traced Torch Light lights and shadows every torch itself: these two rows do nothing then.
    const auto own_torch_rays = [b, torch_di_on] {
      return feature_settings::Upscaling(*b.aa) && b.rt->sun_shadows != 0.f && !torch_di_on();
    };
    const std::string not_with_torch_di = (b.torch_di ? "\nNot used with Path-Traced Torch Light on." : "");
    page.Take({.match = "RayTracedLightImportance", .section = section, .shown = more_lights, .label = "Importance-Sampled Torch Shadows (RIS)",
               .more_tooltip = not_with_torch_di, .enabled = own_torch_rays});
    page.Take({.match = "RayTracedLightSteady", .section = section, .shown = more_lights, .more_tooltip = not_with_torch_di,
               .enabled = own_torch_rays});
    page.Take({.match = "RayTracedLightCount", .section = section, .shown = more_torches, .enabled = torches_work});
    page.Take({.match = "RayTracedLightRange", .section = section, .shown = more_torches, .enabled = torches_work});
#endif
    page.Take({.match = "RayTracedGamePointShadows", .section = section, .shown = more_lights, .only_some_games = true});
    if (b.path_torches) {
      const auto more_path_lights = [more_lights, path_gi] { return more_lights() && path_gi(); };
      const auto more_path_torches = [more_path_lights, more_paths = more(&more_shadows, path_gi)] {
        return more_path_lights() || (rt_scene::PATH_TORCHES_ALONE && more_paths());
      };
      page.Add(new Setting{
          .key = "RayTracedPathTorchLight",
          .binding = &b.rt->path_torch_light,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = rt_scene::PATH_TORCH_LIGHT_DEFAULT,
          .label = (rt_scene::PATH_TORCH_LIGHT_DEFAULT != 0.f ? "Torch Light in Path-Traced GI" : "Torch Light in Path-Traced GI (Experimental)"),
          .section = section,
          .tooltip = "Torches and fires also light the walls and ground the path-traced bounce reflects: warmer light\n"
                     "around fires. Costs more with many fires."
                     + std::string(b.torch_di ? "\nWith real torches in use (Torch Light): always on." : "")
                     + part_of_unified + (b.unified ? "\nWith ReSTIR PT with NRD the bounced light always has them; at Off reflections keep the 32 strongest." : ""),
          .labels = {"Off", "On"},
          // Real torches light what a path meets whatever it says (rt_core.hpp RT_PATH_TORCH_LIGHT).
          .is_enabled = [not_unified] { return not_unified() && !rt_scene::internal::torch_real_wanted.load(std::memory_order_relaxed); },
          .is_visible = more_path_torches,
      });
      if (b.torch_di) {
        page.Add(new Setting{
            .key = "RayTracedTorchDi",
            .binding = &b.rt->torch_di,
            .value_type = SettingValueType::BOOLEAN,
            .default_value = rt_scene::TORCH_DI_DEFAULT,
            .label = "Path-Traced Torch Light",
            .section = section,
            .tooltip = "Torches, fires and lamps light the world by rays, NVIDIA's way (RTXDI): all of them, with soft shadows.\n"
                       "Cleaned by DLSS Ray Reconstruction, else by NVIDIA's NRD, which loses some of their light and needs\n"
                       "much more video memory. If the game stutters then, lower the render scale.\n"
                       "Corners near torches are lighter; a little grain can show where many fires burn.\n"
                       "Off: the game lights them itself, without shadows.\n"
                       "Not tested on AMD and Intel cards yet."
                       + part_of_unified,
            .labels = {"Off", "On"},
            .is_enabled = [torches_work, unified_on] { return torches_work() && !unified_on(); },
            .is_visible = more_lights,
        });
        // ReSTIR PT, which brings its own torches, says so itself.
        page.Add(Note("Path-Traced Torch Light can not run without DLSS Ray Reconstruction here (Log Details says why): lower the render scale to try again.\n"
                      "The mod's older torch shadows stand in.",
                      section, MORE_TINT, [b, rays, torches_work, unified_on] {
                        return rays() && b.rt->local_lights != 0.f && torches_work() && !unified_on() && rt_scene::TorchesStandIn();
                      }));
        page.Add(new Setting{
            .key = "RayTracedKeepLastScene",
            .binding = &b.rt->keep_last_scene,
            .value_type = SettingValueType::BOOLEAN,
            .default_value = 1.f,
            .label = "Keep Last Frame's Scene",
            .section = section,
            .tooltip = "Remembers where everything stood one frame ago, as NVIDIA's RTXDI does.\n"
                       "Moving shadows leave much less of a trail in torch light.\n"
                       "Uses about 0.6 to 3.2 GB of video memory. Turns itself off when memory runs low.\n"
                       "Only without DLSS Ray Reconstruction, or with Global Illumination at ReSTIR PT.",
            .labels = {"Off", "On"},
            .is_enabled = [b, ray_reconstruction, unified_on] { return TorchQualityActs(b, ray_reconstruction() && !dlaa_bridge::bridge.rr_refused, unified_on()); },
            .is_visible = more_torches,
        });
        page.Add(Note("Keep Last Frame's Scene waits: not enough free video memory.", section, WARNING_TINT, [b, ray_reconstruction, unified_on, more_torches] {
          return more_torches() && b.rt->keep_last_scene != 0.f && TorchQualityActs(b, ray_reconstruction() && !dlaa_bridge::bridge.rr_refused, unified_on()) && dlaa_bridge::bridge.shared != nullptr
                 && (std::atomic_ref(dlaa_bridge::bridge.shared->rt_di_ok).load(std::memory_order_relaxed) & dlaa_bridge::RT_DI_OK_SHORT_HISTORY) != 0u;
        }));
        page.Add(new Setting{
            .key = "RayTracedTorchQuality",
            .binding = &b.rt->torch_quality,
            .value_type = SettingValueType::INTEGER,
            .default_value = 0.f,
            .label = "Torch Light Quality (Experimental)",
            .section = section,
            .tooltip = "How many torches each spot tries, and how carefully neighbours share their light (NVIDIA RTXDI's presets).\n"
                       "Fast and Medium: fewer rays, but torch light is darker beside shadows and under trees.\n"
                       "Unbiased and Ultra: no flicker filter, so torch light can flicker a little more. Ultra is the slowest.\n"
                       "Only without DLSS Ray Reconstruction, or with Global Illumination at ReSTIR PT.\n"
                       "With Ray Reconstruction NVIDIA's path tracer picks the torches by your Upscaling Mode.",
            .labels = {"Standard", "Fast", "Medium", "Unbiased", "Ultra"},
            .is_enabled = [b, ray_reconstruction, unified_on] {
              return TorchQualityActs(b, ray_reconstruction() && !dlaa_bridge::bridge.rr_refused, unified_on());
            },
            .is_visible = more_torches,
        });
        page.Add(new Setting{
            .key = "RayTracedTorchLists",
            .binding = &b.rt->torch_lists,
            .value_type = SettingValueType::INTEGER,
            .default_value = 0.f,
            .label = "Torch Lists (Experimental)",
            .section = section,
            .tooltip = "How many torches each small part of the screen keeps to choose from. Higher can clean up torch light\n"
                       "in scenes with very many torches, and needs more video memory.\n"
                       "Needs Path-Traced Torch Light and DLSS Ray Reconstruction. Not used with Global Illumination at ReSTIR PT.",
            .labels = {"Low", "High", "Ultra"},
            .is_enabled = [b, ray_reconstruction, unified_on] {
              return TorchListsAct(b, ray_reconstruction() && !dlaa_bridge::bridge.rr_refused, unified_on());
            },
            .is_visible = more_torches,
        });
        page.Add(new Setting{
            .key = "RayTracedTorchLight",
            .binding = &b.rt->torch_light,
            .value_type = SettingValueType::INTEGER,
            .default_value = TORCH_LIGHT_DEFAULT,
            .label = "Torch Light",
            .section = section,
            .tooltip = "How torches, fires and lamps light the world. Real: like a real flame, very bright close by and fading\n"
                       "naturally (NVIDIA RTX Remix), with NVIDIA's shine on metal, wet stone and skin. Game's Look: the game's\n"
                       "softer, wider glow and its small bright shine.\n"
                       "Needs Path-Traced Torch Light, or Global Illumination at ReSTIR PT. Without them the game lights its\n"
                       "torches itself.",
            .labels = {"Real", "Game's Look"},
            .is_enabled = torch_di_on,  // the helper lights the torches then (rt_scene.hpp SettingsOf: torch_real)
            .is_visible = more_torches,
        });
        page.Add(new Setting{
            .key = "RayTracedTorchBrightness",
            .binding = &b.rt->torch_brightness,
            .default_value = TORCH_BRIGHTNESS_DEFAULT,
            .label = "Torch Brightness",
            .section = section,
            .tooltip = "How bright real torches, fires and lamps are. 100 %: NVIDIA's own brightness (RTX Remix).",
            .min = 25.f,
            .max = 400.f,
            .format = "%.0f%%",
            .is_enabled = torch_di_on,
            .is_visible = [b, more_torches] { return more_torches() && b.rt->torch_light == 0.f; },
        });
      }
    }
    if (b.sprites_every_ray) {
      page.Take({.match = "RayTracedSpriteShadows", .section = section, .shown = more(&more_shadows, ray_traced), .label = "Sprite Soldiers in Ray Tracing",
                 .tooltip = "Flat far soldiers. Sun Only: in the sun's shadows. Every Ray (default): also in ambient light, bounce light, torches and reflections; needs Object Motion Vectors.", .enabled = ray_traced});
    } else {
      page.Take({.match = "RayTracedSpriteShadows", .section = section, .shown = more_rays,
                 .label = (b.far_cards_tested && b.sprites_tested) ? "" : "Sprite Soldier Shadows (Experimental)"});
    }
    page.Take({.match = "RayTracedFarTreeShadows", .section = section, .shown = more_rays,
               .label = b.far_cards_tested ? "" : "Far Tree Shadows (Experimental)"});
    if (b.rays_replace_maps != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedReplaceShadowMaps",
          .binding = b.rays_replace_maps,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = b.rays_replace_maps_tested ? 1.f : 0.f,
          .label = b.rays_replace_maps_tested ? "Rays Replace Shadow Maps" : "Rays Replace Shadow Maps (Experimental)",
          .section = section,
          .tooltip = b.texts->replace_maps_tooltip,
          .is_visible = more_rays,
      });
    }
    if (b.rays_units_out_of_view != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedUnitsOutOfView",
          .binding = b.rays_units_out_of_view,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = b.units_out_of_view_tested ? 1.f : 0.f,
          .label = b.units_out_of_view_tested ? "Shadow Casters Out of View" : "Shadow Casters Out of View (Experimental)",
          .section = section,
          // Under the game's shadow maps those already shadow from behind the camera: there it is what the other rays see.
          .tooltip = b.rays_multiply_maps
                         ? "Trees, buildings, rocks and units behind the camera, as far as the game's shadow distance reaches, stay in\n"
                           "the rays: ray-traced AO and Global Illumination near the screen's edges see them."
                         : "Rays' sun shadows: trees, buildings, rocks and units behind the camera keep their shadows, as far as the game's shadow distance reaches.",
          .is_visible = more_rays,
      });
    }
    if (b.keep_seen_casters) {
      page.Add(new Setting{
          .key = "RayTracedKeepSeenCasters",
          .binding = &b.rt->keep_seen_casters,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Keep Buildings, Trees and Ground Out of View (Experimental)",
          .section = section,
          .tooltip = "Buildings, trees and hills (in battles) behind the camera keep their shadows and reflections.\n"
                     "Off: they leave a few seconds after you look away, hills at once.\n"
                     "Needs Object Motion Vectors (Anti-Aliasing, More Options).",
          .is_enabled = [b] { return feature_settings::AaSettings(*b.aa).object_motion; },
          .is_visible = more(&more_shadows, ray_traced),
      });
    }
    page.Take({.match = "RayTracingSoldiersOutOfView", .section = section, .shown = more(&more_shadows, ray_traced), .only_some_games = true});
    if (b.rays_skip_cascade_trees != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedSkipCascadeTrees",
          .binding = b.rays_skip_cascade_trees,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Skip Trees in Shadow Maps (Experimental)",
          .section = section,
          .tooltip = "Faster in forests. Water, smoke and lit effects lose the trees' shadows; the fog too without Fog Shadows.",
          .is_enabled = [replace = b.rays_replace_maps] { return replace == nullptr || *replace != 0.f; },
          .is_visible = more_rays,
      });
    }
    if (b.rays_skip_cascades != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedSkipCascades",
          .binding = b.rays_skip_cascades,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Skip the Shadow Maps (Experimental)",
          .section = section,
          .tooltip = b.rays_multiply_maps
                         ? "Nothing is drawn into the game's near shadow map: there the sun's shadow comes from the rays alone, the\n"
                           "water's too. Faster with many units and buildings."
                         : "Nothing is drawn into the game's shadow maps. Faster with many units and buildings. Water, smoke and\n"
                           "lit effects lose the sun's shadow; the fog too without Fog Shadows.",
          .is_enabled = [replace = b.rays_replace_maps] { return replace == nullptr || *replace != 0.f; },
          .is_visible = more_rays,
      });
    }
    page.Take({.match = "RayTracedTreeReach", .section = section, .shown = more_rays, .only_some_games = true});
    page.Take({.match = "RayTracedShadowMapSize", .section = section, .shown = more_rays, .only_some_games = true});
    page.Take({.match = "RayTracedShadowCascades", .section = section, .shown = more_rays, .only_some_games = true});
    page.Take({.match = "RayTracedSkipShadowPass", .section = section, .shown = more_rays, .only_some_games = true});
    if (b.rays_one_at_a_place != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedOneAtAPlace",
          .binding = b.rays_one_at_a_place,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "One Model per Place Out of View (Experimental)",
          .section = section,
          .tooltip = "With Shadow Casters Out of View: when the game swaps a model behind the camera for a simpler one or for its\n"
                     "ruin, the old one stops casting.",
          .is_enabled = [casters = b.rays_units_out_of_view] { return casters == nullptr || *casters != 0.f; },
          .is_visible = more_rays,
      });
    }
    if (b.rays_cascade_unit_cut_outs != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedCascadeUnitCutOuts",
          .binding = b.rays_cascade_unit_cut_outs,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Cut-outs on Units Out of View",
          .section = section,
          .tooltip = "With Shadow Casters Out of View: units behind the camera cast with the holes the game cuts in them\n"
                     "(capes, feathers, manes), not as solid shapes.",
          .is_enabled = [casters = b.rays_units_out_of_view] { return casters == nullptr || *casters != 0.f; },
          .is_visible = more_rays,
      });
    }
    if (b.rays_banner_light != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedBannerLight",
          .binding = b.rays_banner_light,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Light Through All Banners (Experimental)",
          .section = section,
          .tooltip = "Every unit banner lets some sunlight through, as thin cloth.",
          // The screen-space shadows' banners too (screen_space_shadows::InstallThin's unit banners).
          .is_visible = [more_rays, more_screen, b] { return more_rays() || (more_screen() && b.sss->banner_light > 0.f); },
      });
    }
    if (b.rays_smooth_edges != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedSmoothEdges",
          .binding = b.rays_smooth_edges,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Smooth Shadow Edges",
          .section = section,
          .tooltip = "Softens the hard edge between light and shade on round towers and columns.",
          .labels = {"Off", "On", "NVIDIA"},
          .is_visible = more_rays,
      });
    }
    if (b.rays_branch_cut_outs != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedBranchCutOuts",
          .binding = b.rays_branch_cut_outs,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Tree Trunk Cut-outs",
          .section = section,
          .tooltip = "Rays see trunks and branches with the holes the game cuts in them.",
          .is_visible = more_rays,
      });
    }
    if (b.rays_unseen_cut_outs != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedUnseenCutOuts",
          .binding = b.rays_unseen_cut_outs,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = (b.unseen_cut_outs_tested ? 1.f : 0.f),
          .label = (b.unseen_cut_outs_tested ? "Cut-outs on More Models" : "Cut-outs on More Models (Experimental)"),
          .section = section,
          .tooltip = "Rays see more unit parts and props with the holes the game cuts in them.",
          .is_visible = more_rays,
      });
    }
    if (b.rays_untraced_casters != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedUntracedCasters",
          .binding = b.rays_untraced_casters,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = *b.rays_untraced_casters,
          .label = (*b.rays_untraced_casters != 0.f ? "Rarer Objects in the Rays" : "Rarer Objects in the Rays (Experimental)"),
          .section = section,
          .tooltip = b.texts->untraced_casters_tooltip,
          .is_visible = more_rays,
      });
    }
    if (b.rays_start_past != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedStartPast",
          .binding = b.rays_start_past,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "No Black Patches on Trunks (Experimental)",
          .section = section,
          .tooltip = "Tree trunks and other placed objects with black patches in AO, shadows and Global Illumination: rays start clear of them. Costs a little.",
          .is_visible = more_rays,
      });
    }
    if (b.rays_trunks_as_drawn != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedTrunksAsDrawn",
          .binding = b.rays_trunks_as_drawn,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Tree Trunks as Drawn (Experimental)",
          .section = section,
          .tooltip = "Rays take every tree trunk in its own shape, each frame: no black patches on trunks. Costs fps in forests.",
          .is_visible = more_rays,
      });
    }
    if (b.rays_faded_parts != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedFadedParts",
          .binding = b.rays_faded_parts,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "No Shadows From Hidden Parts (Experimental)",
          .section = section,
          .tooltip = "Parts of buildings and props the game hides cast no ray-traced shadows. For black spots on tents.",
          .is_visible = more_rays,
      });
    }
    if (b.rays_hills_out_of_view != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedHillsOutOfView",
          .binding = b.rays_hills_out_of_view,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Hills Out of View (Experimental)",
          .section = section,
          .tooltip = std::string(b.has_reflections ? "Hills outside the view give ray-traced AO, Light Bounce and reflections"
                                                   : "Hills outside the view give ray-traced AO and Light Bounce")
                     + (b.hills_keep_far_shadows ? ", and keep their far shadows." : "."),
          .is_visible = more_rays,
      });
    }
    if (b.rays_terrain_count_later != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedTerrainCountLater",
          .binding = b.rays_terrain_count_later,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Terrain Without Waiting (Experimental)",
          .section = section,
          .tooltip = "The game no longer waits for the graphics card to count the ground's triangles for the rays.\n"
                     "After a sudden camera cut a few hills can be missing from the rays for a frame or two.",
          .is_visible = more_rays,
      });
    }
    if (b.rays_grass_counts_later != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedGrassCountsLater",
          .binding = b.rays_grass_counts_later,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Grass Without Waiting (Experimental)",
          .section = section,
          .tooltip = "The game no longer waits for the graphics card to count the grass it places itself for the rays.\n"
                     "Faster in grassy battles and sieges; that grass's shadows can follow it a frame or two late.",
          .is_visible = more_rays,
      });
    }
    page.Take({.match = "RayTracedLightGlow", .section = section, .shown = b.lights_own_row ? std::function<bool()>(more_lights) : more(&more_shadows, rays_or_unified),
               .label = b.texts->light_glow_label, .tooltip = b.texts->light_glow_tooltip, .enabled = torches_work});
    page.Take({.match = "RayTracedSmokeLight", .section = section, .shown = b.lights_own_row ? std::function<bool()>(more_lights) : std::function<bool()>(more_rays),
               .only_some_games = true});
    page.Take({.match = "RayTracedSmokeTorchLevel", .section = section, .shown = b.lights_own_row ? std::function<bool()>(more_lights) : std::function<bool()>(more_rays),
               .only_some_games = true});
    // Swaying copies need Mega Geometry's clusters (NVAPI): elsewhere trees and grass stand still in the rays. By the card's
    // maker alone: an NVIDIA driver without clusters shows the rows too.
    const auto sway_rows = [more_rays, nvidia] { return more_rays() && nvidia(); };
    page.Take({.match = "RayTracedGrassSway", .section = section, .shown = sway_rows});
    page.Take({.match = "RayTracedGrassEveryRay", .section = section, .shown = sway_rows, .only_some_games = true});
    page.Take({.match = "RayTracedSwayRange", .section = section, .shown = sway_rows, .label = "Swaying Shadows Range"});
    page.Take({.match = "RayTracedOffScreenSway", .section = section, .shown = sway_rows, .label = "Off-Screen Sway"});
#if defined(RENODX_TW_TRACED_GI_FORM)
    page.Take({.match = "RayTracedTreeSway", .section = section, .shown = sway_rows, .label = "Swaying Trees at Any Distance"});
#endif
#if !defined(RENODX_TW_TRACED_GI_FORM)
    page.Take({.match = "RayTracedGrassShadowRange", .section = section, .shown = more_rays, .label = "Grass Shadow Range"});
#endif
    page.Take({.match = "RayTracedGrassRange", .section = section, .shown = more_rays});
#if defined(RENODX_TW_TRACED_GI_FORM)
    page.Take({.match = "RayTracedGrassFade", .section = section, .shown = more_rays});
#endif
    page.Take({.match = "RayTracedUnitsRange", .section = section, .shown = more_rays, .label = b.texts->units_range_label,
               .tooltip = b.texts->units_range_tooltip});
    page.Take({.match = "RayTracedBatchedUnits", .section = section, .shown = more_rays});
    page.Add(EmptyLine(section));
  }

  // Ambient occlusion.
  {
    const std::string& section = AO_SECTION;
    const auto gtvbao = ao_is(AO_GTVBAO);
    const auto rays = ao_is(AO_RAYS);
    // The slider's places: the methods this game has, in AoMethod's order.
    std::vector<int> methods = {AO_GAME};
    if (b.has_gtvbao) methods.push_back(AO_GTVBAO);
    methods.push_back(AO_RAYS);
    if (b.has_path_ambient) methods.push_back(AO_PATHS);
    const std::array<std::string, 4> method_labels = {"Game's SSAO", screen_space_label("GT-VBAO"), rays_label("Ray-Traced (RTAO)"),
                                                      rays_label(b.texts->ao_paths_label)};
    std::vector<std::string> labels;
    for (const int method : methods) labels.push_back(method_labels[method]);
    Setting* const method_slider = MethodSlider(
        section, b.texts->ao_tooltip, std::move(labels),
        [b, methods] { return static_cast<int>(std::ranges::find(methods, AoMethodOf(b)) - methods.begin()) % static_cast<int>(methods.size()); },
        [b, methods](int place) { ChooseAo(b, methods[place]); });
#if defined(RENODX_TW_TRACED_GI_FORM)
    // Traced light meets what the AO stands for: nothing reads the AO then, its choice waits [NV: RTXPT 1.9.0 IntroSampleUI.cpp:392-411].
    method_slider->is_enabled = [b] { return AoMethodOf(b) != AO_PATHS; };
#endif
    page.Add(method_slider);
    add_rays_notes(section, [b] { return AoMethodOf(b) >= AO_RAYS; });
#if !defined(RENODX_TW_TRACED_GI_FORM)
    // Right under Path-Traced Ambient (ATN 2026-11-17): its reflections' occlusion (Attila, Thrones: ssr00 / ssr01 by the
    // rays' specular-occlusion lobe), its own conditions kept.
    page.Take({.match = "PathTracedReflectionOcclusion", .section = section, .shown = ao_is(AO_PATHS), .only_some_games = true});
#endif
    page.Take({.match = "Darker shading behind trees and objects: raise Thickness. Lighter around spears: lower it.", .section = section, .shown = gtvbao,
               .label = "Darker shading behind trees and objects: raise Thickness (More Options). Lighter around spears: lower it."});
    page.Take({.match = "ao-presets", .section = section, .shown = gtvbao});
    page.Take({.match = "ssao_strength", .section = section, .shown = gtvbao});
    page.Take({.match = "ssao_radius", .section = section, .shown = gtvbao});
    page.Take({.match = "ssao_resolution", .section = section, .shown = gtvbao, .more_tooltip = finer_at_output});
#if defined(RENODX_TW_TRACED_GI_FORM) && defined(RENODX_TW_TEST_ONE_MARCH)
    page.Add(new Setting{
        .key = "OneMarchTest",
        .binding = &light_bounce::internal::one_march_row,
        .value_type = SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "One March (Test)",
        .section = section,
        .tooltip = "GT-VBAO and GT-VBGI from one shared search instead of one each.\n"
                   "To compare: pause, switch, wait a second.",
        .labels = {"Off", "On"},
        .is_visible = gtvbao,
    });
#endif
    page.Take({.match = "RayTracedAONvidiaReach", .section = section, .shown = rays, .label = "NVIDIA Reach"});
    page.Take({.match = "RayTracedAORange", .section = section, .shown = rays, .label = "Range"});
    page.Take({.match = "RayTracedAORays", .section = section, .shown = rays, .label = "Rays"});
#if defined(RENODX_TW_TRACED_GI_FORM)
    page.Take({.match = "RayTracedAOQuarter", .section = section, .shown = rays, .label = "Rate"});
#else
    page.Take({.match = "RayTracedAOQuarter", .section = section, .shown = rays, .label = "Rate",
               .more_tooltip = (finer_at_output.empty() ? "" : "\nBelow 100% render scale with Effects at Output Resolution on, Quarter can trace every pixel.")});
#endif
    page.Take({.match = "RayTracedAOForm", .section = section, .shown = [gtvbao, rays] { return gtvbao() || rays(); }, .label = "Darkens", .only_some_games = true});
#if !defined(RENODX_TW_TRACED_GI_FORM)
    Row kept_cube = {.match = "RayTracedPathKeptCube", .section = section, .shown = ao_is(AO_PATHS), .label = "Steady Bounce Light (Experimental)",
                     .more_tooltip = part_of_unified};
    if (b.unified) {
      kept_cube.enabled = [b, not_unified] { return feature_settings::Upscaling(*b.aa) && not_unified(); };
    }
    page.Take(kept_cube);
#endif
    page.Take({.match = "RayTracedPathProbeSky", .section = section, .shown = ao_is(AO_PATHS), .only_some_games = true});
#if defined(RENODX_TW_TRACED_GI_FORM)
    page.Add(Note("Comes with the ray-traced or path-traced Global Illumination below. Another method: change that first.", section, MORE_TINT, ao_is(AO_PATHS)));
#else
    page.Add(Note("Follows Global Illumination below (its Path-Traced settings).", section, MORE_TINT, ao_is(AO_PATHS)));
#endif
    // GT-VBAO's More Options, its Thickness too (GT-VBGI's, which reads it, opens it with GT-VBAO off).
    const auto thickness_read = [b] { return AoMethodOf(b) == AO_GTVBAO || GiMethodOf(b) == GI_GTVBGI; };
    page.Add(MoreOptions(section, &more_ao, thickness_read));
    page.Take({.match = "ssao_thickness", .section = section, .shown = more(&more_ao, thickness_read),
               .tooltip = "How thick objects are taken to be (GT-VBAO and GT-VBGI).\n"
                          "Lower: light gets behind thin things; higher: darker behind them.",
               .enabled = always});
    const auto more_gtvbao = more(&more_ao, gtvbao);
    for (const auto* key : {"ssao_quality", "ssao_directions", "ssao_auto_thickness"}) {
      page.Take({.match = key, .section = section, .shown = more_gtvbao});
    }
    page.Take({.match = "ssao_sky", .section = section, .shown = more_gtvbao, .only_some_games = true});
    // GT-VBAO's own march (light_bounce.hpp SharesMask) does its work.
    page.Take({.match = "ssao_exact_depth", .section = section,
               .shown = [more_gtvbao] { return more_gtvbao() && (!light_bounce::SharesMask() || light_bounce::SharesBounce()); }, .only_some_games = true});
    // Temporal Edge Fix: the games whose AO history is ao_filter.hpp's alone (lighting_settings.hpp).
    page.Take({.match = "ssao_temporal", .section = section, .shown = more_gtvbao});
    page.Take({.match = "ssao_edge_fix", .section = section, .shown = more_gtvbao, .only_some_games = true});
    page.Take({.match = "ssao_denoise", .section = section, .shown = more_gtvbao});
    page.Add(EmptyLine(section));
  }

  // Global Illumination; without it the rays' rows for it kept hidden (their saved values stay).
  if (!b.has_gi) {
    for (const auto* key : {"RayTracedLightBounceRays", "RayTracedLightBounceResolution", "RayTracedLightBounceRange", "PathTracingBounces",
                            "RayTracedPathSer", "RayTracedSharc", "RayTracedSharcForm", "RayTracedSharcDepth", "RayTracedSharcDetail", "RayTracedSharcLeaves", "RayTracedSharcUpdates", "RayTracedReuseBalanced"}) {
      page.Keep(key);
    }
  } else {
    const std::string& section = GI_SECTION;
    const auto gtvbgi = gi_is(GI_GTVBGI);
    const auto on = [b] { return GiMethodOf(b) != GI_OFF; };
    // The slider's places: the methods this game has, in GiMethod's order.
    std::vector<int> gi_methods = {GI_OFF};
    if (b.has_gtvbgi) gi_methods.push_back(GI_GTVBGI);
    gi_methods.insert(gi_methods.end(), {GI_RAYS, GI_PATHS});
    if (b.unified) gi_methods.push_back(GI_UNIFIED);
    const std::array<std::string, 5> gi_labels = {"Off", screen_space_label("GT-VBGI"), rays_label("Ray-Traced (One Bounce)"),
                                                  rays_label("Path-Traced (ReSTIR GI)"), "Path-Traced (ReSTIR PT, Experimental)"};
    std::vector<std::string> gi_places;
    for (const int method : gi_methods) gi_places.push_back(gi_labels[method]);
    page.Add(MethodSlider(section,
                          std::string(b.texts->gi_tooltip_start)
#if defined(RENODX_TW_TRACED_GI_FORM)
                              + (b.has_gtvbgi ? "GT-VBGI (visibility bitmask): from what is on screen. One Bounce: one ray a pixel, lit where it lands,\n"
                                                "also off screen; the sky where it meets nothing. ReSTIR GI: path tracing, several bounces, also from off\n"
#else
                              + (b.has_gtvbgi ? "GT-VBGI (visibility bitmask): from what is on screen. One Bounce: DXR rays through the scene,\n"
                                                "nothing guessed behind what the camera sees. ReSTIR GI: path tracing, several bounces, also from off\n"
#endif
                                                "screen, its samples reused over frames and between neighbours. Heavy. The last two need an upscaler."
                                              : "One Bounce: DXR rays through the scene, nothing guessed behind what the camera sees.\n"
                                                "ReSTIR GI: path tracing, several bounces, also from off screen, its samples reused over frames\n"
                                                "and between neighbours. Heavy. Both need an upscaler.")
                              + (b.unified ? "\nReSTIR PT (Experimental): NVIDIA's newest path tracer does bounced light, torches and sky in one (needs\n"
                                             "up to 3 GB more video memory, and Ray Reconstruction or a Ray Tracing Denoiser other than Built-in, which\n"
                                             "needs some more). With Ray Reconstruction reflections and water too."
                                           : "")
                              + b.texts->gi_tooltip_end,
                          std::move(gi_places),
                          [b, gi_methods] {
                            return static_cast<int>(std::ranges::find(gi_methods, GiMethodOf(b)) - gi_methods.begin()) % static_cast<int>(gi_methods.size());
                          },
                          [b, gi_methods](int place) { ChooseGi(b, gi_methods[place]); }));
    add_rays_notes(section, [b] { return GiMethodOf(b) >= GI_RAYS; });
    page.Add(Note("With GT-VBAO a little too bright by day; best with Ray-Traced or Path-Traced Ambient Occlusion.", section, MORE_TINT,
                  [b] { return GiMethodOf(b) >= GI_RAYS && AoMethodOf(b) == AO_GTVBAO && light_bounce::SharesMask(); }));
    if (b.unified) {
      // What ReSTIR PT does now: the first of these lines that holds.
      const auto chosen = [b] { return GiMethodOf(b) == GI_UNIFIED && feature_settings::Upscaling(*b.aa) && !dlaa_bridge::RaysRefused(); };
      const auto reconstructs = [ray_reconstruction] { return ray_reconstruction() && !dlaa_bridge::bridge.rr_refused; };
      const auto denoised = [b, reconstructs] { return reconstructs() || rt_scene::HelperDenoises(*b.rt, false); };
      const auto able = [chosen, denoised] { return chosen() && denoised(); };
      const auto bounce_asks = [b] { return rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).bounce_pt; };
      const auto status = [&](const char* text, rt_scene::UnifiedState state) {
        page.Add(Note(text, section, MORE_TINT, [able, bounce_asks, state] {
          return ((able() && !screen_space_shadows::AmbientNotAsExpected()) || bounce_asks()) && rt_scene::UnifiedStateNow() == state;
        }));
      };
      page.Add(Note("ReSTIR PT needs DLSS Ray Reconstruction (NVIDIA RTX cards: Anti-Aliasing above) or a Ray Tracing Denoiser other than Built-in. ReSTIR GI runs instead.", section,
                    WARNING_TINT, [chosen, denoised] { return chosen() && !denoised(); }));
      page.Add(Note("Waiting: another mod changed the game's ambient light.", section, WARNING_TINT,
                    [able] { return able() && screen_space_shadows::AmbientNotAsExpected(); }));
      status("ReSTIR PT is running.", rt_scene::UnifiedState::RUNS);
      status("ReSTIR PT is getting ready.", rt_scene::UnifiedState::GETTING_READY);
      status("ReSTIR PT is off until the game restarts: the graphics card was reset. ReSTIR GI runs.", rt_scene::UnifiedState::PAUSED);
      status("ReSTIR PT needs more free video memory: lower the render scale or free some. It starts by itself once there is room.",
             rt_scene::UnifiedState::NO_ROOM);
      status("ReSTIR PT does not run (Log Details says why).", rt_scene::UnifiedState::FALLS_BACK);
      settings->push_back(new Setting{
          .key = "PathTracedUnified",
          .binding = &b.rt->unified,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Path-Traced (ReSTIR PT)",
          .section = section,
          .labels = {"Off", "On"},
      });
      page.Keep("PathTracedUnified");
      // The Light Bounce alone by ReSTIR PT (rt_scene.hpp Sliders::bounce_pt).
      page.Add(new Setting{
          .key = "RayTracedBouncePt",
          .binding = &b.rt->bounce_pt,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "ReSTIR PT with NRD (Experimental)",
          .section = section,
          .tooltip = "With NRD (Ray Reconstruction off), NVIDIA's newest path tracer makes the bounced light, torches included, at\n"
                     "every pixel. Needs about 1 GB more video memory at 4K; without that room ReSTIR GI goes on. Off: ReSTIR GI.",
          .labels = {"Off", "On"},
          // Not in the mode, which NRD cleans too: it brings the bounced light itself.
          .is_visible = [b, ray_reconstruction, unified_on] {
            return GiMethodOf(b) >= GI_PATHS && feature_settings::Upscaling(*b.aa) && rt_scene::NrdChosen(*b.rt) && !ray_reconstruction() && !unified_on();
          },
      });
      page.Add(new Setting{
          .key = "PathTracedUnifiedQuality",
          .binding = &b.rt->unified_quality,
          .value_type = SettingValueType::INTEGER,
          .default_value = 1.f,
          .label = "Path Tracing Quality",
          .section = section,
          .tooltip = "NVIDIA's three presets. Medium: NVIDIA's default. Fast: more grain where new things appear.\n"
                     "Ultra: one more bounce and better matched neighbours, heavier.",
          .labels = {"Fast", "Medium", "Ultra"},
          .is_visible = [unified_on, bounce_asks] { return unified_on() || bounce_asks(); },  // refused too: another quality asks again
      });
      // 1: RTXDI's sample (maxBounceDepth 3). 2 and 3: RTXPT's default and its two highest presets.
      // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/UserInterface.cpp:395 (Medium); NVIDIA-RTX RTXPT@303b408:Rtxpt/SampleUI.h:226,
      // SampleUI.cpp:54-81.
      page.Add(new Setting{
          .key = "PathTracedUnifiedBounces",
          .binding = &b.rt->unified_bounces,
          .value_type = SettingValueType::INTEGER,
          .default_value = 1.f,
          .label = "Bounces",
          .section = section,
          .tooltip = "How many surfaces light can bounce off before it reaches what you see. 1: NVIDIA's default for ReSTIR PT.\n"
                     "2: more light in shaded places, heavier; the reflections get heavier too. 3: hardly more than 2: the game's\n"
                     "surfaces are dark, so few light paths get that far.",
          .min = 1.f,
          .max = 3.f,
          .format = "%d",
          .is_visible = restir_pt_on,
      });
      page.Add(new Setting{
          .key = "PathTracedNewAreas",
          .binding = &b.rt->pt_fallback,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Light Reuse in New Areas",
          .section = section,
          .tooltip = "What a place starts with when it has just come into view. On: light from the last picture: calmer in dark rooms,\n"
                     "but new ground can be too dark for a moment. Off: its own light only. Auto: On at Fast, Off at Medium and Ultra.",
          .labels = {"Auto", "On", "Off"},
          .is_visible = restir_pt_on,
      });
      page.Add(new Setting{
          .key = "PathTracedNoCaustics",
          .binding = &b.rt->no_caustics,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Path Tracing without Caustics (Experimental)",
          .section = section,
          .tooltip = "Leaves out the light that shiny things throw onto dull ones: fewer bright specks, a little less light.\n"
                     "Mirrors, shine and Water Caustics stay as they are. Needs Hit Materials on.",
          .labels = {"Off", "On"},
          .is_visible = restir_pt_on,
      });
      page.Add(new Setting{
          .key = "PathTracedUnifiedReflections",
          .binding = &b.rt->unified_reflections,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Reflections in Path Tracing",
          .section = section,
          .tooltip = "Shared Paths: shine, mirrors and water use the same light paths as everything else, NVIDIA's way.\n"
                     "Smoke and fire show in them with Smoke Shadows on.\n"
                     "Own Pass: the separate reflection rays.",
          .labels = {"Shared Paths", "Own Pass"},
          // Where the choice counts (rt_scene::SettingsOf `reflections_unified`).
          .is_visible = [b, unified_on, ray_reconstruction] {
            return unified_on() && (ray_reconstruction() || (rt_scene::NrdChosen(*b.rt) && b.rt->reflection_material == 0.f)) && ReflectionMethodOf(b) == REFLECTION_RAYS
                   && rt_scene::internal::WholeReflections();
          },
      });
    }
    page.Take({.match = "gi-presets", .section = section, .shown = gtvbgi});
#if defined(RENODX_TW_TRACED_GI_FORM)
    // GT-VBGI's alone: traced light has none (addon.cpp's present).
    page.Take({.match = "light_bounce_strength", .section = section,
               .shown = [b, on] { return on() && !(GiMethodOf(b) >= GI_FIRST_PATHS && feature_settings::Upscaling(*b.aa)); }});
#else
    page.Take({.match = "light_bounce_strength", .section = section, .shown = on});
#endif
    page.Take({.match = "light_bounce_radius", .section = section, .shown = gtvbgi});
    page.Take({.match = "light_bounce_resolution", .section = section, .shown = gtvbgi, .more_tooltip = finer_at_output});
    page.Take({.match = "RayTracedLightBounceRays", .section = section, .shown = unless_restir_pt(gi_traced), .label = "Rays"});
#if defined(RENODX_TW_TRACED_GI_FORM)
    page.Take({.match = "RayTracedLightBounceResolution", .section = section, .shown = unless_restir_pt(gi_traced), .label = "Resolution",
               .more_tooltip = "\nSmall contact shadows follow it."});
    const auto range_shown = [unified_on, gi_traced] { return unified_on() || gi_traced(); };  // one row for both forms
#else
    page.Take({.match = "RayTracedLightBounceResolution", .section = section, .shown = unless_restir_pt(gi_traced), .label = "Resolution",
               .more_tooltip = finer_at_output});
    page.Take({.match = "RayTracedLightBounceRange", .section = section, .shown = unless_restir_pt(gi_traced), .label = "Range"});
    const auto range_shown = restir_pt_on;
#endif
    if (b.unified) {
      page.Add(new Setting{
          .key = "PathTracedUnifiedRange",
          .binding = &b.rt->unified_range,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Range",
          .section = section,
          .tooltip = "How far light travels. No limit: NVIDIA's way. Shorter is faster, but what is farther away counts as\n"
                     "open sky: large halls and valleys get too bright.",
          .labels = {"No limit", "100 m", "50 m", "25 m"},
          .is_enabled = upscaling,
          .is_visible = range_shown,
      });
    }
#if defined(RENODX_TW_TRACED_GI_FORM)
    // Two rows of each pixel's own paths: under Ray Reconstruction, not in ReSTIR PT (dlaa_helper/rt_path.hlsli BOUNCE_CAMERA_RANGE,
    // PATH_SUB_SAMPLING); grey while another row shares the paths' samples between pixels.
    const auto own_paths_shown = [path_gi, ray_reconstruction, restir_pt_on] { return path_gi() && ray_reconstruction() && !restir_pt_on(); };
    const auto own_paths = [b, upscaling] {
      const rt_scene::Settings settings = rt_scene::SettingsOf(*b.rt, *b.aa, 1.f);
      return upscaling() && !rt_scene::internal::SharesSamples(settings, settings.ray_reconstruction, settings.unified);
    };
    page.Add(new Setting{
        .key = "RayTracedBounceCameraRange",
        .binding = &b.rt->bounce_camera_range,
        .value_type = SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Bounced Light Distance (Experimental)",
        .section = section,
        .tooltip = "Surfaces farther from the camera than this get no light from other surfaces, only sun, torches and sky.\n"
                   "Faster on slow cards, but far places look flat and dark. NVIDIA's forest demo uses 50 m. 0: no limit.",
        .min = 0.f,
        .max = 500.f,
        .format = "%d m",
        .is_enabled = own_paths,
        .is_visible = own_paths_shown,
    });
    page.Add(new Setting{
        .key = "RayTracedPathsByDlss",
        .binding = &b.rt->paths_by_dlss,
        .value_type = SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Fewer Rays by DLSS Mode (Experimental)",
        .section = section,
        .tooltip = "Bounced light from fewer pixels, as in NVIDIA's path tracer: half of them in DLSS Performance and Ultra Performance,\n"
                   "three of four in the other modes. Faster on slow cards, a little more noise.\n"
                   "Needs one ray a pixel and DLSS Input at Before Tone Mapping.",
        .labels = {"Off", "On"},
        // As the helper takes it (dlaa_helper/rt_d3d12.hpp, RT_RESTIR_PRESET_PATHS) and rt_scene::SettingsOf `preset_paths` asks for it.
        .is_enabled = [b, own_paths] {
          return own_paths() && rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).light_bounce_rays == 1
                 && anti_aliasing::internal::BeforeToneMap(feature_settings::AaSettings(*b.aa));
        },
        .is_visible = own_paths_shown,
    });
    page.Add(new Setting{
        .key = "PathTracedSkyLight",
        .binding = &b.rt->sky_light,
        .value_type = SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Sky Light",
        .section = section,
        .tooltip = "Game's Look: the sky lights the ground as in the original game.\n"
                   "NVIDIA's: the sky you see is what lights it.\n"
                   "Takes about 50 MB of video memory; nothing extra with ray-traced\n"
                   "reflections or Fog on Reflected and Bounced Light on.",
        .labels = {"Game's Look", "NVIDIA's"},
        .is_enabled = upscaling,
        .is_visible = range_shown,
    });
    page.Add(Note("No sky picture to use here, as on the campaign map: Game's Look stays on.", section, MORE_TINT, [b, range_shown, upscaling] {
      return b.rt->sky_light != 0.f && range_shown() && upscaling() && rt_scene::internal::sky_picture_missing.load(std::memory_order_relaxed);
    }));
#endif
    page.Take({.match = "PathTracingBounces", .section = section, .shown = unless_restir_pt(path_gi), .label = "Bounces"});
    page.Add(MoreOptions(section, &more_gi, on));
    const auto more_on = more(&more_gi, on);
    const auto more_search = more(&more_gi, gtvbgi);
    page.Take({.match = "light_bounce_quality", .section = section, .shown = more_search});
    page.Take({.match = "light_bounce_directions", .section = section, .shown = more_search});
    // Not in ReSTIR PT: its denoiser, Ray Reconstruction or NRD, turns both off (light_bounce.hpp).
    page.Take({.match = "light_bounce_temporal", .section = section, .shown = unless_unified(more_on)});
    // Not where another denoiser has the light either: Ray Reconstruction, or the helper's NRD the rays'.
    page.Take({.match = "light_bounce_denoise", .section = section, .shown = unless_unified([more_on, denoised, gi_traced, denoiser] {
                 return more_on() && !(light_bounce::NRD_BUILT && (denoised() || (gi_traced() && denoiser() != ray_regeneration::DENOISER_BUILT_IN)));
               })});
    // Not under Path-Traced: the paths' bounces and SHaRC carry the light (light_bounce.hpp SetRayTraced).
    page.Take({.match = "light_bounce_multi_bounce", .section = section,
               .shown = [more_on, b, upscaling] { return more_on() && !(GiMethodOf(b) >= GI_FIRST_PATHS && upscaling()); }});
    page.Take({.match = "light_bounce_checkerboard", .section = section, .shown = more_search});
    page.Take({.match = "light_bounce_backface", .section = section, .shown = more_search});
    page.Take({.match = "light_bounce_auto_thickness", .section = section, .shown = more_search});
    page.Take({.match = "light_bounce_directional", .section = section, .shown = more_search, .only_some_games = true});
#if defined(RENODX_TW_TRACED_GI_FORM)
    // Only where the game's light buffer has samples (not anti_aliasing::GameMsaa, which knows it under a temporal method alone). Added per
    // draw, nobody notes them: always.
    page.Take({.match = "light_bounce_msaa_pixel", .section = section, .shown = [more_on] {
                 return more_on() && (light_bounce::internal::light_with_samples.load(std::memory_order_relaxed) != nullptr
                                      || light_bounce::internal::composite_form.load(std::memory_order_relaxed) == light_bounce::internal::FORM_PER_DRAW);
               }, .only_some_games = true});
#else
    page.Take({.match = "light_bounce_msaa_pixel", .section = section, .shown = more_on, .only_some_games = true});
#endif
    page.Take({.match = "GlobalIlluminationGameSky", .section = section, .shown = more_on, .only_some_games = true});
    const auto traced_by_paths = [b] { return GiMethodOf(b) >= GI_FIRST_PATHS; };
    const auto more_paths = more(&more_gi, traced_by_paths);
    const auto more_reuse = more(&more_gi, unless_restir_pt(path_gi));
    // With ReSTIR PT too: its new paths and SHaRC's own rays are sorted; its reuse passes, the water's paths and the reflections are not.
    page.Take({.match = "RayTracedPathSer", .section = section, .shown = unless_refused(dlaa_bridge::RT_DI_OK_NO_SORTING, more_paths),
               .label = "Shader Execution Reordering", .dxr12 = true});
    page.Take({.match = "RayTracedSharc", .section = section, .shown = more_paths, .label = "SHaRC Radiance Cache",
               .more_tooltip = (b.unified ? "\nWith ReSTIR PT: for the colours of what is off screen, and for reflections with rays of their own." : ""), .dxr12 = true});
    page.Take({.match = "RayTracedSharcForm", .section = section, .shown = more_paths, .label = "Radiance Cache Form", .dxr12 = true});
    page.Take({.match = "RayTracedSharcDepth", .section = section, .shown = more_paths, .label = "Radiance Cache Depth", .dxr12 = true});
    page.Take({.match = "RayTracedSharcDetail", .section = section, .shown = more_paths, .label = "Radiance Cache Detail", .dxr12 = true});
    page.Take({.match = "RayTracedSharcLeaves", .section = section, .shown = more_paths, .label = "Leaves Share Cells", .dxr12 = true});
    page.Take({.match = "RayTracedSharcUpdates", .section = section, .shown = more_paths, .label = "Radiance Cache Updates", .dxr12 = true});
    page.Take({.match = "RayTracedReuseBalanced", .section = section, .shown = more_reuse});
#if !defined(RENODX_TW_TRACED_GI_FORM)
    page.Add(new Setting{
        .key = "RayTracedPathShortRange",
        .binding = &b.rt->path_short_range,
        .value_type = SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Short Ray Light Fix (Experimental)",
        .section = section,
        .tooltip = (b.rays_hit_materials != nullptr
                       ? "Truer bounce light in narrow gaps and where walls meet the ground. Costs a little.\n"
                         "No effect with SHaRC Radiance Cache or Hit Materials on: they already do this."
                       : "Truer bounce light in narrow gaps and where walls meet the ground. Costs a little.\n"
                         "No effect with SHaRC Radiance Cache on: it already does this."),
        .labels = {"Off", "On"},
        .is_visible = more_reuse,
    });
#endif
    page.Add(EmptyLine(section));
  }

  // Reflections, and the water they fall on.
  if (b.has_reflections || b.ssr_hierarchical != nullptr) {
    const std::string& section = REFLECTIONS_SECTION;
    // The method with the Rays and Denoiser rows: AMD's.
    const auto hierarchical = reflections_are(b.has_amd_reflections ? REFLECTION_AMD : REFLECTION_HIERARCHICAL);
    const auto rays = reflections_are(REFLECTION_RAYS);
    if (b.ssr_hierarchical != nullptr) {
      std::vector<std::string> labels = {"Game's SSR", b.texts->reflections_middle_label};
      if (b.has_amd_reflections) labels.emplace_back("AMD FidelityFX");
      const int rays_place = static_cast<int>(labels.size());
      if (b.has_reflections) labels.push_back(rays_label(b.texts->reflections_rays_label));
      page.Add(MethodSlider(section, b.texts->reflections_tooltip, std::move(labels), [b, rays_place] { return std::min(ReflectionMethodOf(b), rays_place); },
                            [rays_place](int place) { ChooseReflections((place == rays_place) ? REFLECTION_RAYS : place); }));
    } else {
      page.Add(MethodSlider(section, b.texts->reflections_tooltip, {"Game's SSR", "Ray-Traced (DXR, Experimental)"}, [b] { return (ReflectionMethodOf(b) == REFLECTION_RAYS) ? 1 : 0; },
                            [](int place) { ChooseReflections((place == 1) ? REFLECTION_RAYS : REFLECTION_GAME); }));
    }
    add_rays_notes(section, [b] { return ReflectionMethodOf(b) == REFLECTION_RAYS; });
    page.Take({.match = "ssr_quality", .section = section, .shown = [b] { return ReflectionMethodOf(b) != REFLECTION_RAYS; }, .label = "Quality", .only_some_games = true});
    // Every Pixel alone under Ray Reconstruction (feature_settings.hpp ReflectionRays): no row.
    page.Take({.match = "ssr_rays", .section = section, .shown = [hierarchical, denoised] { return hierarchical() && !denoised(); },
               .label = "Rays", .more_tooltip = finer_at_output, .only_some_games = true});
    page.Take({.match = "SSRDenoiser", .section = section, .shown = hierarchical, .label = "Denoiser", .only_some_games = true});
    if (b.has_reflections) {
      // What ReSTIR PT's shared paths never read (rt_scene::SettingsOf).
      const auto own_rays = [b, rays] { return rays() && !rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).reflections_unified; };
      page.Take({.match = "RayTracedReflectionSamples", .section = section, .shown = own_rays, .label = "Samples"});
      // NVIDIA's and AMD's reflections from the screen take it too.
      const auto rays_or_screen = [b, rays] { return rays() || (b.has_amd_reflections && ReflectionMethodOf(b) != REFLECTION_GAME); };
      page.Take({.match = "RayTracedReflectionMaterial", .section = section, .shown = rays_or_screen, .only_some_games = true});
      page.Take({.match = "RayTracedReflectionLimit", .section = section, .shown = own_rays, .only_some_games = true});
      page.Take({.match = "RayTracedReflectionReuse", .section = section, .shown = rays, .label = "Reuse"});
      page.Take({.match = "RayTracedWaterReflections", .section = section, .shown = rays, .label = b.texts->water_reflections_label, .tooltip = b.texts->water_reflections_tooltip});
      // Under whole reflections the helper asks it of its Built-in denoiser alone (rt_d3d12.hpp whole_outputs).
      page.Take({.match = "RayTracedWaterSteady", .section = section, .shown = [own_rays, denoised, denoiser] {
                   return own_rays() && (!rt_scene::internal::WholeReflections() || (!denoised() && denoiser() == ray_regeneration::DENOISER_BUILT_IN));
                 }});
#if !defined(RENODX_TW_TRACED_GI_FORM)
      page.Take({.match = "RayTracedWaterSoft", .section = section, .shown = own_rays});
#endif
      page.Take({.match = "RayTracedFarWater", .section = section, .shown = rays, .only_some_games = true});
      page.Take({.match = "RayTracedReflectionGraze", .section = section, .shown = rays});
      page.Take({.match = "RayTracedReflectionLight", .section = section, .shown = rays, .only_some_games = true});
      // In Attila 64 (ReSTIR PT is a method) the haze lies on the Light Bounce's paths too, and on NVIDIA's and AMD's reflections from the screen.
      page.Take({.match = "RayTracedReflectionFog", .section = section,
                 .shown = [b, rays_or_screen, gi_traced] { return rays_or_screen() || (b.unified && gi_traced()); },
                 .only_some_games = true});
      page.Take({.match = "RayTracedReflectionLobe", .section = section, .shown = rays, .only_some_games = true});
#if !defined(RENODX_TW_TRACED_GI_FORM)
      page.Take({.match = "RayTracedSpecularOcclusion", .section = section, .shown = always, .label = b.texts->specular_occlusion_label});
#endif
      page.Take({.match = "RayTracedSkipGameReflections", .section = section, .shown = rays, .only_some_games = true});
      page.Take({.match = "RayTracedSharpReflections", .section = section, .shown = rays, .only_some_games = true});
    }
    page.Take({.match = "WaterClarity", .section = section, .shown = always, .only_some_games = true});
    page.Take({.match = "WaterCaustics", .section = section, .shown = always, .label = b.texts->water_caustics_label, .only_some_games = true});
    page.Add(EmptyLine(section));
  }

  // What every ray-traced effect shares.
  {
    const std::string& section = RT_SECTION;
    if (b.has_fog_shadows) {
      page.Take({.match = "RayTracedFogShadows", .section = section, .shown = upscaling, .label = b.texts->fog_shadows_label, .tooltip = b.texts->fog_shadows_tooltip});
      page.Take({.match = "RayTracedFogLight", .section = section, .shown = upscaling, .only_some_games = true});
    } else {
      page.Keep("RayTracedFogShadows");
    }
    page.Add(Note("Needs an upscaler (Anti-Aliasing above).", section, MORE_TINT, no_upscaler));
    page.Add(MoreOptions(section, &more_rt, [b, upscaling] { return upscaling() || b.engine_code != nullptr; }));
    const auto more_rt_rows = more(&more_rt, upscaling);
    if (b.engine_code != nullptr) {
      page.Add(new Setting{
          .key = "FasterGameCpuCode",
          .binding = b.engine_code,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Faster Game CPU Code",
          .section = section,
          .tooltip = "Faster versions of some of the game's own CPU code (soldiers, sprites and more), same results.\n"
                     "Parts another mod already changed are left as that mod made them.",
          .is_visible = more(&more_rt, always),
      });
    }
    page.Take({.match = "FasterRenderLists", .section = section, .shown = more(&more_rt, always), .only_some_games = true});
    page.Take({.match = "FasterTorchLight", .section = section, .shown = more(&more_rt, always), .only_some_games = true});
    page.Take({.match = "FasterGrass", .section = section, .shown = more(&more_rt, always), .only_some_games = true});
    page.Add(new Setting{
        .key = "RayTracingDenoiser",
        .binding = &b.rt->denoiser,
        .value_type = SettingValueType::INTEGER,
        .default_value = 1.f,
        .label = "Ray Tracing Denoiser",
        .section = section,
        .tooltip = std::string(b.has_reflections ? "Cleans the ray-traced shadows, AO, Light Bounce and reflections when DLSS Ray Reconstruction is off.\n"
                                                 : "Cleans the ray-traced shadows, AO and Light Bounce when DLSS Ray Reconstruction is off.\n")
                   + (b.torch_di ? "Built-in: the mod's own filters, soft sun shadows and torches by NVIDIA's.\n"
                                 : "Built-in: the mod's own filters, soft sun shadows by NVIDIA's.\n")
                   + "NRD: NVIDIA's denoisers for everything, steadier, uses more memory.",
        .labels = {"Built-in", "NRD"},
        .is_visible = [more_rt_rows, denoised] { return more_rt_rows() && !denoised() && !ray_regeneration::Offered(); },
    });
    // The same row on an AMD card that can run AMD's denoiser, its default there: a second one, for a row has one default and the
    // other cards keep theirs. Its key: ray_regeneration.hpp; it has none yet when Defaults reads the page, so no preset
    // button brings AMD's back after its code stopped the helper.
    ray_regeneration::row = new Setting{
        .binding = &b.rt->denoiser_fsr,
        .value_type = SettingValueType::INTEGER,
        .default_value = static_cast<float>(ray_regeneration::DENOISER_RAY_REGENERATION),
        .label = "Ray Tracing Denoiser",
        .section = section,
        .tooltip = std::string("Cleans the ray-traced light. AMD FSR Ray Regeneration: AMD's denoiser for Radeon RX 9000 and newer.\n"
                               "New and not tested on a real AMD card yet: pick NRD if anything looks wrong.")
                   + (b.torch_di ? "\nTorches and ReSTIR PT's light are always cleaned by NRD." : ""),
        .labels = {"Built-in", "NRD", "AMD FSR Ray Regeneration"},
        .is_visible = [more_rt_rows, denoised] { return more_rt_rows() && !denoised() && ray_regeneration::Offered(); },
    };
    page.Add(ray_regeneration::row);
    if (b.nrd_exact) {
      page.Add(new Setting{
          .key = "RayTracedNrdExact",
          .binding = &b.rt->nrd_exact,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "NRD Exact Light (Experimental)",
          .section = section,
          .tooltip = "NRD loses a little of the light it cleans (about 2% of the bounced light). On: it keeps it.\n"
                     "Costs up to 2% of the ray tracing time on a fast card and video memory: 150 MB at 1080p, 260 MB at 1440p,\n"
                     "560 MB at 4K, half as much again with ReSTIR PT. Without room for it NRD stays as with Off.",
          .labels = {"Off", "On"},
          .is_visible = [more_rt_rows, denoised, denoiser, gi_traced, reflections_are] {
            return more_rt_rows() && !denoised() && denoiser() == ray_regeneration::DENOISER_NRD && (gi_traced() || reflections_are(REFLECTION_RAYS)());
          },
      });
    }
    if (b.river_mirror) {
      page.Add(new Setting{
          .key = "RayTracedRiverMirror",
          .binding = &b.rt->river_mirror,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "River Mirror in Rays (Experimental)",
          .section = section,
          .tooltip = "How much battle rivers and lakes mirror inside reflections and bounce light.\n"
                     "Game's: as the river you see. Real Water: mirrors less, shows more of its bed.",
          .labels = {"Game's (15%%)", "Real Water (2%%)"},
          .is_visible = [more_rt_rows, gi_traced, reflections_are] { return more_rt_rows() && (gi_traced() || reflections_are(REFLECTION_RAYS)()); },
      });
    }
    // The bounce light's and the reflections' hits alone read them (rt_core.hpp Update), so not among the shadows' rows.
    if (b.rays_hit_materials != nullptr) {
      const auto more_hits = [more_rt_rows, gi_traced, reflections_are] { return more_rt_rows() && (gi_traced() || reflections_are(REFLECTION_RAYS)()); };
      page.Add(new Setting{
          .key = "RayTracedHitMaterials",
          .binding = b.rays_hit_materials,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Hit Materials (Experimental)",
          .section = section,
          .tooltip = "Reflections and bounced light show the real textures of buildings, ground, trees and grass.\n"
                     "Off: average colours. Costs some fps.",
          .labels = {"Off", "On"},
          .is_visible = more_hits,
      });
      page.Add(new Setting{
          .key = "RayTracedWaterInLight",
          .binding = &b.rt->water_in_light,
          .value_type = SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Water in Bounced Light (Experimental)",
          .section = section,
          .tooltip = "How light passes through rivers and seas after its first bounce.\n"
                     "Straight: faster. Bend: water also mirrors and bends it.\n"
                     "Auto: Bend at Ultra quality, else Straight.",
          .labels = {"Auto", "Straight", "Bend"},
          // One Bounce's rays go on nowhere: the paths' and the reflections' alone read it.
          .is_visible = [b, more_hits, reflections_are] {
            return more_hits() && (GiMethodOf(b) >= GI_FIRST_PATHS || reflections_are(REFLECTION_RAYS)()) && *b.rays_hit_materials != 0.f;
          },
      });
      // The helper refuses them also while they wait for ReSTIR PT's memory, about half a second at a battle's start: said behind 5 s.
      page.Add(Note("Hit Materials can't run now. Too little free video memory: tried again in the next battle.\n"
                    "After a graphics driver reset: restart the game.",
                    section, WARNING_TINT,
                    [b, more_hits, since = std::chrono::steady_clock::time_point::max()]() mutable {
                      const auto now = std::chrono::steady_clock::now();
                      const bool refused = *b.rays_hit_materials != 0.f && dlaa_bridge::RefusesHitMaterials();
                      since = (refused ? std::min(since, now) : std::chrono::steady_clock::time_point::max());
                      return refused && now - since >= std::chrono::seconds(5) && more_hits();
                    }));
      page.Take({.match = "RayTracedLeafLight", .section = section, .shown = [b, more_hits] { return *b.rays_hit_materials != 0.f && more_hits(); }});
    }
    // NRD's AO only (Ray Tracing Denoiser NRD without Ray Reconstruction: NVIDIA runs no NRD under it, R-1994), never with
    // Path-Traced AO (SettingsOf turns the rays' AO off): rt_core.hpp Settings::faster_ao.
    page.Add(new Setting{
        .key = "RayTracedFasterAo",
        .binding = &b.rt->faster_ao,
        .value_type = SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Faster AO (Experimental)",
        .section = section,
        .tooltip = "Cheaper ambient occlusion: up to 4 ms faster in forests, slightly darker on sides and under objects.\n"
                   "Not at AO Rate Half Resolution.",
        .labels = {"Off", "On"},
        .is_visible = [more_rt_rows, denoised, denoiser, b] {
          return more_rt_rows() && !denoised() && denoiser() != ray_regeneration::DENOISER_BUILT_IN && b.rt->ambient_quarter != 2.f && AoMethodOf(b) == AO_RAYS;
        },
    });
    const auto more_micromaps = unless_refused(dlaa_bridge::RT_DI_OK_NO_MICROMAPS, more_rt_rows);
    page.Take({.match = "RayTracedLeafMicromaps", .section = section, .shown = more_micromaps, .label = "Opacity Micromaps (Leaves)", .dxr12 = true});
    page.Take({.match = "RayTracedGpuMicromaps", .section = section, .shown = more_micromaps, .label = "Opacity Micromaps: GPU Baking",
               .tooltip = "Opacity Micromaps baked on the graphics card (NVIDIA's way) instead of CPU threads:\n"
                          "frees the CPU, and new grass's and leaves' shadows settle sooner.",
               .dxr12 = true});
    page.Take({.match = "RayTracedFastLeafShadows", .section = section, .shown = more_micromaps, .label = "Fast Leaf Shadows",
               .tooltip = "With Opacity Micromaps (Leaves) on, rays no longer test each leaf's and blade's exact cut-out:\n"
                          "faster shadows under trees and in fields, but coarser and darker.",
               .dxr12 = true});
    if (b.placed_objects != nullptr) {
      page.Add(new Setting{
          .key = "RayTracedPlacedObjects",
          .binding = b.placed_objects,
          .value_type = SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Placed Objects",
          .section = section,
          .tooltip = "Buildings, rocks, trees and weapons enter the ray tracing once: faster, and they cast from off screen.",
          .is_visible = more_rt_rows,
      });
    }
    page.Add(new Setting{
        .key = "RayTracedTlasBuild",
        .binding = &b.rt->tlas_fast_build,
        .value_type = SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "TLAS Build",
        .section = section,
        .tooltip = "Fast Trace: faster rays, a slightly slower scene build each frame (NVIDIA's advice).\n"
                   "Fast Build: the opposite; try it if your graphics card is slow at building the scene.",
        .labels = {"Fast Trace", "Fast Build"},
        .is_visible = more_rt_rows,
    });
    page.Take({.match = "RayTracedDebugView", .section = section, .shown = more_rt_rows});
    page.Take({.match = "RayTracedSceneTest", .section = section, .shown = more_rt_rows});
    page.Take({.match = "RayTracedReflectionLimitTest", .section = section, .shown = more_rt_rows, .only_some_games = true});
    page.Take({.match = "RayTracedReflectionFaint", .section = section, .shown = more_rt_rows, .only_some_games = true});
    page.Take({.match = "Record Ray Tracing Profile (30 s)", .section = section, .shown = more_rt_rows});
    page.Take({.match = "Check AO Guides (One Frame)", .section = section, .shown = more_rt_rows});
    page.Take({.match = "Time Each Pass (One Frame)", .section = section, .shown = more_rt_rows, .only_some_games = true});
    page.Take({.match = "Forward Census (One Frame)", .section = section, .shown = more_rt_rows, .only_some_games = true});
    // At Strength 0 the Global Illumination slider says Off by itself (GiMethodOf).
    page.Take({.match = "Light Bounce (Lighting) is off: the Ray-Traced Light Bounce does nothing without it.", .section = section,
               .shown = [] { return false; }, .only_some_games = true});
    page.Take({.match = "RayTracedDebugLog", .section = section, .shown = more_rt_rows});
    if (b.pixel_trace != nullptr) {
      b.pixel_trace->section = section;
      b.pixel_trace->is_visible = more_rt_rows;
      page.Add(b.pixel_trace);
    }
    page.Add(EmptyLine(section));
  }

  page.Finish({lighting_settings::AO_SECTION, lighting_settings::GI_SECTION, feature_settings::SSS_SECTION, feature_settings::AA_SECTION}, RT_SECTION);
  page_defaults = page.Defaults(AA_SECTION);
  // The presets leave Shadow Map Size alone (it needs a restart; Graphics 2 of 2's presets set it), Log Details, Faster
  // Game CPU Code, Faster Render Lists, Faster Torch Light and Faster Grass (not a look).
  std::erase_if(page_defaults, [](const auto& value) {
    return value.first == "GraphicsShadowMapSize" || value.first == "RayTracedDebugLog" || value.first == "FasterGameCpuCode"
           || value.first == "FasterRenderLists" || value.first == "FasterTorchLight" || value.first == "FasterGrass";
  });
  // ATN 2026-11-17 "For every single game, the LOD bias for everything should be on": every preset turns Texture LOD Bias
  // on All Textures on, though Defaults leaves Anti-Aliasing out (the bias's own level stays the player's).
  if (b.lod_bias_trilinear != nullptr) {
    page_defaults.emplace_back("AntiAliasingTextureLodBiasTrilinear", 1.f);
  }
  // A look of its own in that section: every preset puts it back too (a game without the row skips it).
  page_defaults.emplace_back("SharperGround", 0.f);
  for (const std::string& section : Sections()) renodx::utils::settings::section_tints.emplace_back(section, TITLE_TINT);
}

}  // namespace twattila::graphics_page
