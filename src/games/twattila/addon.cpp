/*
 * Copyright (C) 2024 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#define ImTextureID ImU64

#define RENODX_MODS_SWAPCHAIN_VERSION 2
#define DEBUG_LEVEL_0
// Threaded Draw Recording, Parallel Instance Fill and Fill With Draw Recording (draw_recording.hpp, instance_fill.hpp) are
// built into this add-on; the other TW add-ons share those headers without them.
#define TWATTILA_DRAW_RECORDING 1
#if defined(_WIN64)
// The material at ray hits (R-2386): Attila 64 alone. The terrain's part so far, off until rt_terrain::Use turns it on.
#define TWATTILA_HIT_MATERIALS
// The traced global illumination's official form (R-2385): Attila 64 alone; the other Total War add-ons and 32-bit Attila share the
// headers without it.
#define RENODX_TW_TRACED_GI_FORM
#define RT_LIGHT_LIST 1  // every torch with the rays, no count and no range (rt_light_table.h)
#define TWATTILA_ANTI_LAG  // AMD Anti-Lag 2 (anti_lag.hpp): Attila 64 alone
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../mods/shader.hpp"
#include "../../mods/swapchain.hpp"
#include "../../utils/detour.hpp"
#include "../../utils/float16.hpp"
#include "../../utils/path.hpp"
#include "../../utils/platform.hpp"
#include "../../utils/resource_upgrade.hpp"
#include "../../utils/settings.hpp"
#include "../talesofarise_dlss/pixel_trace.hpp"
#include "../twrome2/engine_tweaks.hpp"
#include "./graphics_hooks.hpp"
#include "./anti_aliasing.hpp"
#include "./ao_at_sun.hpp"
#include "./ao_pass.hpp"
#include "./ao_readers.hpp"
#include "./attila64_plugin/cpu_isa.hpp"
#include "./attila64_plugin/perffix_module.hpp"
#include "./attila64_plugin_link.hpp"
#include "./blended_foliage.hpp"
#include "./bloom_every_pixel.hpp"
#include "./buffer_pool.hpp"
#include "./cpu_sets.hpp"
#include "./device_loss.hpp"
#include "./display_peak.hpp"
#include "./draw_dispatch.hpp"
#include "./effect_sheets.hpp"
#include "./effect_update.hpp"
#include "./engine_code.hpp"
#include "./engine_tests.hpp"
#include "./feature_settings.hpp"
#include "./fog_layers.hpp"
#include "./forward_census.hpp"
#include "./forward_shadows.hpp"
#include "./credits.hpp"
#include "./grass_fade.hpp"
#include "./grass_once.hpp"
#include "./graphics_page.hpp"
#include "./old_addon_files.hpp"
#include "./psycho35_settings.hpp"
#include "./late_light.hpp"
#include "./water_builds.hpp"
#include "./light_bounce.hpp"
#include "./lighting_settings.hpp"
#include "./module_version.hpp"
#include "./native_hook_lifetime.hpp"
#include "./particle_layer.hpp"
#include "./pass_timing.hpp"
#ifdef TWATTILA_HIT_MATERIALS
#include "./rt_terrain_bake.hpp"
#endif
#include "./rt_scene.hpp"
#include "./scene_exposure.hpp"
#include "./screen_space_shadows.hpp"
#include "./see_through.hpp"
#include "./shadow_pass.hpp"
#include "./sharper_ground.hpp"
#include "./start_files.hpp"
// RENODX_TW_SET's key "memory": the constant buffer ring's own reservations beside the address space.
#define RENODX_TEST_HOOKS_MEMORY twattila::buffer_pool::Reserved
#include "./test_hooks.hpp"
#if defined(RENODX_TW_TRACED_GI_FORM)
#include "./borrowed_draws.hpp"
#include "./borrowed_ground.hpp"
#include "./torch_di_host.hpp"
#include "./torch_body.hpp"
#endif
#include "./ui_limit.hpp"
#include "./water_effects.hpp"
#include "./water_light.hpp"
#include "./worker_pool.hpp"
#include "./smoke_cards_splat_gs.h"
#include "./smoke_map.hpp"
#include "./ssr_hiz.hpp"
#include "./shared.h"
#include "./soldier_host.hpp"
#include "./frame_gamma.hlsli"
#include "./nis_sharpen.hpp"
#include "./reshade_addons.hpp"

constexpr char BUILD_DATE[] = __DATE__;
constexpr char BUILD_TIME[] = __TIME__;

namespace {

// A 64-bit build of this add-on only ever runs under the 64-bit port of Attila (the retail game is 32-bit): there the
// game's code is not empire.retail.dll, and every engine-code path stays off. Every port-only line sits inside
// `if constexpr (ATTILA64)`, so the 32-bit add-on compiles none of it.
constexpr bool ATTILA64 = sizeof(void*) == 8;

// The port: a tone mapper target without an upgrade (a renderer asking for another 8-bit format) keeps the HDR output
// 8-bit. A game target that is already RGBA16F (as on 32-bit) needs no clone. Said once; reset at detach.
std::atomic_bool tone_mapper_target_warned = false;

inline void WarnToneMapperTarget(reshade::api::device* device, reshade::api::resource_view rtv) {
  if (rtv.handle == 0u || tone_mapper_target_warned.load(std::memory_order_relaxed)) return;
  const reshade::api::resource resource = device->get_resource_from_view(rtv);
  if (resource.handle == 0u) return;
  bool upgraded = true;
  reshade::api::resource_desc desc = {};
  renodx::utils::resource::GetResourceInfo(resource, [&](const renodx::utils::resource::ResourceInfo& info) {
    upgraded = info.is_clone || info.clone_target != nullptr
               || info.desc.texture.format == reshade::api::format::r16g16b16a16_float;
    desc = info.desc;
  });
  if (upgraded || tone_mapper_target_warned.exchange(true)) return;
  renodx::utils::log::w("[Total War] 64-bit Attila: the tone mapper's target (format ", static_cast<uint32_t>(desc.texture.format), ", ",
                        desc.texture.width, "x", desc.texture.height, ") has no upgrade");
}

ShaderInjectData shader_injection;
// Settings Mode: 0 HDR & Effects, 1 Graphics 1 of 2 (lighting), 2 Graphics 2 of 2 (engine graphics), 3 CPU (the port
// only).
float current_settings_mode = 0.f;

bool IsHDRMode() {
  return shader_injection.hdr >= 1.f;
}

bool IsHdrOutput() {
  return shader_injection.swap_chain_encoding != 2.f;
}

bool IsPsychoV30Mode() {
  return shader_injection.hdr == 1.f;
}

bool IsPsychoV31Mode() {
  return shader_injection.hdr == 2.f;
}

bool IsPsychoV35Mode() {
  return shader_injection.hdr == 3.f;
}

// Hue Clip Emulation's default (test/tw_psychov35's hue report: closest to Attila's SDR picture).
constexpr float HUE_CLIP_DEFAULT = 40.f;

// PsychoV30 has no V25-style highlight-only saturation control. Recommended
// saturation values therefore target V30's adaptation-relative LMS purity.
// rendering_mode: PsychoV35 (3) in all the HDR ones (ATN 2026-11-12; Reset too: no Extended mode here), every mode's
// sliders at their defaults.
// ATN: Highlight Saturation 0.70 and Hue Shift 0.04 in the HDR ones (their defaults; the SDR preset keeps 1 and 0.15),
// video AutoHDR 0.20 in the Recommended ones, off in Reset; Sky Debanding off (too heavy).
void ApplyHDRPreset(
    float rendering_mode,
    float highlights,
    float purity_scale,
    float bloom,
    float auto_exposure_highlight_protection,
    float vfx_base_brightness,
    float vfx_weather,
    float vfx_snow,
    float hue_shift,
    float video_autohdr,
    float highlight_saturation = 0.7f,
    float highlight_hue_shift = 0.04f) {
  std::vector<std::pair<std::string, float>> values = {
      {"tonemapper", rendering_mode},
      {"gamma_correction", 1.f},
      {"highlights", highlights},
      {"shadows", 1.f},
      {"contrast", 1.f},
      {"purity_scale", purity_scale},
      {"cone_response_exponent", 1.f},
      {"hue_shift", hue_shift},
      {"bloom", bloom},
      {"lensflare", 1.f},
      {"vignette", 1.f},
      {"distortion", 1.f},
      {"dof", 1.f},
      {"auto_exposure_highlight_protection", auto_exposure_highlight_protection},
      {"vfx_base_brightness", vfx_base_brightness},
      {"vfxweather", vfx_weather},
      {"vfxsnow", vfx_snow},
      {"some_indicators", 1.0f},
      {"v31_exposure", 1.f},
      {"v31_highlights", 1.f},
      {"v31_shadows", 1.f},
      {"v31_contrast", 1.f},
      {"v31_highlight_contrast", 1.f},
      {"v31_shadow_contrast", 1.f},
      {"v31_flare", 0.f},
      {"v31_saturation", 1.f},
      {"v31_dechroma", 0.f},
      {"v31_highlight_saturation", highlight_saturation},
      {"v31_roll_off", 1.f},
      {"v31_gamut_compression", 1.f},
      {"v31_gamut_compression_mode", 1.f},
      {"v31_highlight_hue_shift", highlight_hue_shift},
      {"v31_highlight_saturation_shift", 0.f},
      {"video_autohdr", video_autohdr},
      {"sky_deband", 0.f},
      {"sky_smooth", 0.f},
      {"sky_smooth_strength", 1.f},
      {"fog_strength", 1.f},
      {"game_mid_tones", 0.f},
  };
  const auto v35 = twattila::psycho35::Defaults(HUE_CLIP_DEFAULT);
  values.insert(values.end(), v35.begin(), v35.end());
  renodx::utils::settings::UpdateSettings(values);
}

// SDR: Attila's own tonemapper and look (ATN 2026-11-01: this ran the HDR pipeline, PsychoV31, darker than the game);
// the game's and the UI's white are the monitor's own (no Paper White / UI nits to set), so the HDR boosts off.
void ApplySdrPreset() {
  ApplyHDRPreset(0.f, 1.f, 1.00f, 1.f, 0.f, 1.f, 1.f, 1.f, 1.f, 0.f, 1.f, 0.15f);
}

// Recommended: no VFX boost (right for any peak); Output Auto takes it once when Windows HDR comes on after a first start
// without HDR.
void ApplyRecommendedPreset() {
  ApplyHDRPreset(3.f, 1.f, 1.00f, 0.35f, 0.f, 1.f, 1.f, 1.f, 2.f, 0.2f);
}

void OnToneMapperDrawn(reshade::api::command_list* cmd_list) {
  twattila::screen_space_shadows::OnTonemapDrawn(cmd_list);
  twattila::anti_aliasing::OnTonemapDrawn(cmd_list);
  twattila::rt_scene::OnTonemapDrawn(cmd_list);
}

#define UpgradeRTVReplaceShader(value)                                                                \
  {                                                                                                   \
      value,                                                                                          \
      {                                                                                               \
          .crc32 = value,                                                                             \
          .code = __##value,                                                                          \
          .on_draw = [](auto* cmd_list) {                                                             \
            auto rtvs = renodx::utils::swapchain::GetRenderTargets(cmd_list);                         \
            if constexpr (ATTILA64) {                                                                 \
              for (auto rtv : rtvs) {                                                                 \
                WarnToneMapperTarget(cmd_list->get_device(), rtv);                                    \
              }                                                                                       \
            }                                                                                         \
            bool changed = false;                                                                     \
            for (auto rtv : rtvs) {                                                                   \
              changed |= renodx::mods::swapchain::ActivateCloneHotSwap(cmd_list->get_device(), rtv);  \
            }                                                                                         \
            if (changed) {                                                                            \
              renodx::mods::swapchain::FlushDescriptors(cmd_list);                                    \
              renodx::mods::swapchain::RewriteRenderTargets(cmd_list, rtvs.size(), rtvs.data(), {0}); \
            }                                                                                         \
            return true; },                                                                           \
          .on_drawn = OnToneMapperDrawn,                                                              \
      },                                                                                              \
  }

renodx::mods::shader::CustomShaders custom_shaders;
renodx::utils::settings::Settings settings;

// Late light's triggers (late_light.hpp): what of the game's ends its late draws.
// ReShade names the game's own texture; the late draws went into its RGBA16F twin where that is on (light_bounce.hpp SwitchTwin).
bool OnLateLightCopy(reshade::api::command_list* cmd_list, reshade::api::resource source, reshade::api::resource) {
  if (twattila::late_light::Waiting()) {
    if (auto* native = twattila::rt_scene::internal::NativeContext(cmd_list); native != nullptr) {
      auto copied = source;
      renodx::utils::resource::GetResourceInfo(source, [&copied](const renodx::utils::resource::ResourceInfo& info) {
        if (info.clone_enabled && info.clone.handle != 0u) copied = info.clone;
      });
      twattila::late_light::OnCopy(native, reinterpret_cast<ID3D11Resource*>(copied.handle));
    }
  }
  return false;
}
void OnLateLightBind(reshade::api::command_list* cmd_list, uint32_t, const reshade::api::resource_view*, reshade::api::resource_view) {
  if (twattila::late_light::Waiting()) {
    if (auto* native = twattila::rt_scene::internal::NativeContext(cmd_list); native != nullptr) twattila::late_light::OnBind(native);
  }
}
bool OnLateLightReader(reshade::api::command_list* cmd_list) {
  if (twattila::late_light::Waiting()) {
    if (auto* native = twattila::rt_scene::internal::NativeContext(cmd_list); native != nullptr) twattila::late_light::OnReader(native);
  }
  return twattila::rt_scene::OnReflectionDraw(cmd_list);
}

void BuildRuntimeData() {
  custom_shaders = {
      UpgradeRTVReplaceShader(0x8BF6B657),
      UpgradeRTVReplaceShader(0x2C8169CA),
      UpgradeRTVReplaceShader(0xFEA9F9E2),
      UpgradeRTVReplaceShader(0xBA446301),
      UpgradeRTVReplaceShader(0xB7FBF3E2),
      UpgradeRTVReplaceShader(0xA2D88FCD),
      UpgradeRTVReplaceShader(0xCC79C76F),
      UpgradeRTVReplaceShader(0x836B7901),
      UpgradeRTVReplaceShader(0xF42FDDC6),
      UpgradeRTVReplaceShader(0x95398068),  // t09 constant tone mapper with bloom
      UpgradeRTVReplaceShader(0x6E20B0EF),  // t10 constant tone mapper
      __ALL_CUSTOM_SHADERS,
  };
  // Those with the game's Distortion: the haze that bends the picture goes to frame generation too.
  for (const uint32_t haze_shader : {0xFEA9F9E2, 0xB7FBF3E2, 0xCC79C76F, 0xF42FDDC6}) {
    custom_shaders[haze_shader].on_drawn = [](auto* cmd_list) {
      OnToneMapperDrawn(cmd_list);
      twattila::anti_aliasing::OnHazeDrawn(cmd_list);
    };
  }
#if defined(RENODX_TW_TRACED_GI_FORM)
  // The tone mappers of the light buffer's twin: its light at least 0 and its alpha 1, as R11G11B10F reads (the same picture there).
  custom_shaders[0x8BF6B657].code = __light_twin_tone_mapper_t00;
  custom_shaders[0x95398068].code = __light_twin_tone_mapper_t09;
  custom_shaders[0x6E20B0EF].code = __light_twin_tone_mapper_t10;
  // The others below 100% render scale: no read past the 3D's edge.
  custom_shaders[0x2C8169CA].code = __edge_hold_tone_mapper_t01;
  custom_shaders[0xFEA9F9E2].code = __edge_hold_tone_mapper_t02;
  custom_shaders[0xBA446301].code = __edge_hold_tone_mapper_t03;
  custom_shaders[0xB7FBF3E2].code = __edge_hold_tone_mapper_t04;
  custom_shaders[0xA2D88FCD].code = __edge_hold_tone_mapper_t05;
  custom_shaders[0xCC79C76F].code = __edge_hold_tone_mapper_t06;
  custom_shaders[0x836B7901].code = __edge_hold_tone_mapper_t07;
  custom_shaders[0xF42FDDC6].code = __edge_hold_tone_mapper_t08;
#endif
  // The point lights with the game's point light shadows (pointlight08-39): the game's bytes but at a traced draw.
  twattila::rt_scene::TakePointShadowLightCodes(&custom_shaders);
  // The reflections' two blurs (reflections_blur_x, _y, _y_half): the game's own shaders draw, ours are for whole ray-traced
  // reflections (and NVIDIA's screen-space ones: ssr_nvidia.hpp binds them) alone.
  for ([[maybe_unused]] size_t index = 0; const uint32_t hash : {0xAEA114D4u, 0xEAF8F13Bu, 0x81D33CEFu}) {
#if defined(RENODX_TW_TRACED_GI_FORM)
    twattila::ssr_nvidia::blur_codes[index++] = custom_shaders[hash].code;
#endif
    custom_shaders.erase(hash);
  }
  // The reflections' draws (ssr00, ssr01; ssr02-05 their Shader Model 4 / 4.1 builds): the ray-traced reflections, else the
  // depth pyramid (rt_scene.hpp, ssr_hiz.hpp). The game's MSAA builds (ssr06, ssr07) have neither, only the AO's place (below).
  for (const uint32_t hash : {0x66006BEAu, 0x47D75349u, 0x485F33D7u, 0x0AC579F6u, 0x8E734BAAu, 0xC8BD2B2Fu}) {
    custom_shaders[hash].on_draw = ATTILA64 ? OnLateLightReader : twattila::rt_scene::OnReflectionDraw;
    custom_shaders[hash].on_drawn = twattila::rt_scene::OnReflectionDrawn;
#if defined(RENODX_TW_TRACED_GI_FORM)
    if (twattila::surface_export::BorrowAsked()) {
      custom_shaders[hash].on_drawn = [](reshade::api::command_list* cmd_list) {
        // First: OnReflectionDrawn takes the pass's own occlusion out again.
        if (auto* native = twattila::light_bounce::internal::NativeContext(cmd_list); native != nullptr) {
          twattila::borrowed_ground::OnGroundLight(native);
        }
        twattila::rt_scene::OnReflectionDrawn(cmd_list);
      };
    }
#endif
  }
#if defined(RENODX_TW_TRACED_GI_FORM)
  // The Shader Model 5 builds alone have NVIDIA's screen-space reflections.
  for (const uint32_t hash : {0x66006BEAu, 0x47D75349u}) {
    custom_shaders[hash].on_draw = [](reshade::api::command_list* cmd_list) { return twattila::rt_scene::PrepareReflectionDraw(cmd_list, true); };
  }
  for (const uint32_t hash : {0x5724C43Au, 0x1469E169u, 0x42F48C08u, 0x97F6C9FCu}) {
    custom_shaders[hash].on_draw = twattila::rt_scene::OnMultisampledReflectionDraw;
    custom_shaders[hash].on_drawn = twattila::rt_scene::OnMultisampledReflectionDrawn;
  }
#endif

  // Lens flares 00-03 and the vignette: part of frame generation's HUD-less image.
  for (const uint32_t hash : {0x37FA1283u, 0x177AC333u, 0xF0153CB5u, 0x1125AA01u, 0x2C002375u}) {
    custom_shaders[hash].on_draw = twattila::anti_aliasing::OnOutputEffectDraw;
    custom_shaders[hash].on_drawn = twattila::anti_aliasing::OnOutputEffectDrawn;
  }
  // The far trees' cards in the sun shadow maps (trees00_0xF5545825, The Dawnless Days' trees01_0xE801920D): 64-bit only, like the
  // steady maps.
  if constexpr (!ATTILA64) {
    custom_shaders.erase(0xF5545825);
    custom_shaders.erase(0xE801920D);
  }
  // The game's own MLAA (mlaa00_0xE311B98C): 64-bit only (the 32-bit add-on is frozen). Not one of the UpgradeRTV entries: the
  // 3D portraits run the same pass on the scene's light picture.
  if constexpr (!ATTILA64) {
    custom_shaders.erase(0xE311B98C);
  }
  // The sun disc (sun00_0x72799792): the main view's jitter, 64-bit (the frozen 32-bit add-on keeps the game's shader).
  // RENODX_TW_TEST_SUN_JITTER, any value (its cost A/B only; unset as players get it): the game's shader.
  if (ATTILA64 && GetEnvironmentVariableW(L"RENODX_TW_TEST_SUN_JITTER", nullptr, 0) == 0) {
    custom_shaders[0x72799792].on_draw = twattila::anti_aliasing::OnSunDiscDraw;
  } else {
    custom_shaders.erase(0x72799792);
    if constexpr (ATTILA64) {
      renodx::utils::log::i("[Total War] Sun disc jitter: off (RENODX_TW_TEST_SUN_JITTER): the game's shader");
    }
  }
  twattila::sharper_ground::SetUp(&custom_shaders);
  // The bloom's bright pass over the whole picture (bloom_every_pixel.hpp): a test switch, off.
  twattila::bloom_every_pixel::SetUp(&custom_shaders, __bloom_every_pixel);

  // Settings ////////////////////////////////////////////////////////////////////////////////////////////////////////////////
  // PsychoV31 sliders: 0 - max, 1 = its own (PsychoV35's: twattila/psycho35_settings.hpp).
  const auto v31_slider = [](const std::string& key, float* binding, const std::string& label, const std::string& tooltip,
                             float max = 2.f, float default_value = 1.f) {
    return new renodx::utils::settings::Setting{
        .key = key,
        .binding = binding,
        .default_value = default_value,
        .label = label,
        .section = "PsychoV31",
        .tooltip = tooltip,
        .max = max,
        .format = "%.2f",
        .is_enabled = IsPsychoV31Mode,
        .is_visible = IsPsychoV31Mode,
    };
  };

  settings = {
    new renodx::utils::settings::Setting{
        .key = "SettingsMode",
        .binding = &current_settings_mode,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .can_reset = false,
        .label = "Settings Mode",
        .labels = {"HDR & Effects", "Graphics 1 of 2", "Graphics 2 of 2"},
        .is_global = true,
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::TEXT,
        .label = "Use these in-game settings: Gamma 20 and Brightness 10.",
        .section = "General",
        .tint = 0xFFD23C,
    },
    twattila::graphics_page::Note(twattila::graphics_page::FULL_DOWNLOAD_NOTE, "General", twattila::graphics_page::WARNING_TINT,
                                  [] { return !twattila::dlaa_bridge::HelperInstalled(); }),
    // Peak //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "peak_white_nits",
        .binding = &shader_injection.peak_white_nits,
        .default_value = 400.f,
        .can_reset = false,
        .label = "Peak",
        .section = "General",
        .tooltip = "Maximum brightness output in nits. Starts at your display's own peak.",
        .min = 100.f,
        .max = 10000.f,
        // .format = "%.2f",
        // .parse = [](float value) { return value / 80.f; },
        .on_change_value = &twattila::display_peak::OnChange,
        .is_visible = IsHdrOutput,
    },
    // Paper White //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "diffuse_white_nits",
        .binding = &shader_injection.diffuse_white_nits,
        .default_value = 203.f,
        .label = "Paper White",
        .section = "General",
        .tooltip = "Brightness of the game's white in nits: the whole picture gets brighter or darker with it.\n"
                   "203 = the HDR standard.",
        .min = 1.f,
        .max = 500.f,
        // .format = "%.2f",
        // .parse = [](float value) { return value / 80.f; },
        .is_visible = IsHdrOutput,
    },
    new renodx::utils::settings::Setting{
        .key = "graphics_white_nits",
        .binding = &shader_injection.graphics_white_nits,
        .default_value = 203.f,
        .label = "UI",
        .section = "General",
        .tooltip = "Brightness of the interface's white in nits.",
        .min = 1.f,
        .max = 500.f,
        // .format = "%.2f",
        // .parse = [](float value) { return value / 80.f; },
        .is_visible = IsHdrOutput,
    },
    new renodx::utils::settings::Setting{
        .key = "tonemapper",
        .binding = &shader_injection.hdr,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 3.f,
        .label = "Rendering Mode",
        .section = "General",
        .tooltip = "SDR: Attila's original SDR tonemapper.\n"
                   "HDR (PsychoV30): the HDR pipeline with PsychoV30.\n"
                   "HDR (PsychoV31): the HDR pipeline with PsychoV31, more grading sliders.\n"
                   "HDR (PsychoV35): the HDR pipeline with Musa's PsychoV35 and Hue Clip Emulation (default; the Recommended presets).",
        .labels = {"SDR", "HDR (PsychoV30)", "HDR (PsychoV31)", "HDR (PsychoV35)"},
    },
    new renodx::utils::settings::Setting{
        .key = "gamma_correction",
        .binding = &shader_injection.gamma_correction,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Gamma Correction",
        .section = "General",
        .tooltip = "The game's gamma 2.0 picture as a gamma 2.2 display shows it (deeper shadows), in every Rendering Mode.\n"
                   "Off: gamma 2.0; Rendering Mode SDR keeps the in-game Gamma.",
        .labels = {"Off (In-game Gamma value)", "On (Gamma 2.2)"},
    },
        new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Reset to default",
        .group = "preset-line-1",
        .tooltip = "The HDR defaults: PsychoV35, the game's own bloom and effect brightness. Stays as it is: Peak, Paper White,\n"
                   "UI, Output, Video Dithering, the particle rows and the other pages.",
        .on_change = []() {
          ApplyHDRPreset(3.f, 1.f, 1.00f, 1.f, 0.f, 1.f, 1.f, 1.f, 1.f, 0.f);
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended: no VFX boost",
        .group = "preset-line-1",
        .tooltip = "PsychoV35 with less bloom; weapon fire and weather effects at the game's brightness.\n"
                   "Right for any display. Display calibration is preserved.",
        .on_change = []() { ApplyRecommendedPreset(); },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended: All Conditions",
        .group = "preset-line-1",
        .tooltip = "For every weather: little bloom, Modded Auto Exposure, fire and smoke 2.3 times as bright, snow, rain and\n"
                   "sparks 1.5 times. Peak, Paper White and UI stay.",
        .on_change = []() {
          ApplyHDRPreset(3.f, 1.f, 1.00f, 0.1f, 1.f, 2.3f, 1.0f, 1.5f, 2.f, 0.2f);
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended: Day/Dry/Rain",
        .group = "preset-line-2",
        .tooltip = "For days and rain: as All Conditions, but fire and smoke 4.4 times as bright, blood and storm fog twice.\n"
                   "Peak, Paper White and UI stay.",
        .on_change = []() {
          ApplyHDRPreset(3.f, 1.f, 1.00f, 0.1f, 1.f, 4.4f, 2.f, 1.5f, 2.f, 0.2f);
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended: Night/Snow/Fog",
        .group = "preset-line-2",
        .tooltip = "For nights, snow and fog: as All Conditions, but fire and smoke 1.8 times as bright, blood and storm fog\n"
                   "0.7 times. Peak, Paper White and UI stay.",
        .on_change = []() {
          ApplyHDRPreset(3.f, 1.f, 1.00f, 0.1f, 1.f, 1.8f, 0.7f, 1.5f, 2.f, 0.2f);
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "SDR (monitors without HDR)",
        .group = "preset-line-3",
        .tooltip = "For SDR monitors: Rendering Mode SDR (Attila's own picture) and Output SDR (restart the game if it was\n"
                   "HDR), no VFX boost, no video AutoHDR. The game's and the UI's white are your monitor's own white.",
        .tint = 0xFFC107,
        .on_change = []() {
          ApplySdrPreset();
          renodx::utils::settings::UpdateSettings({{"SwapChainEncoding", 2.f}});
        },
    },
    // FPS Limit //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "highlights",
        .binding = &shader_injection.highlights,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Highlights",
        .section = "Psycho V30",
        .tooltip = "Brightness above mid gray. 1 = unchanged, 2 = much brighter.\n"
                   "Below 0.4 very bright light, of any color, comes out darker than less bright light.",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    new renodx::utils::settings::Setting{
        .key = "purity_scale",
        .binding = &shader_injection.purity_scale,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Saturation / Purity",
        .section = "Psycho V30",
        .tooltip = "Strength of the colors. 0 = black and white, 1 = unchanged, 2 = strongest.",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    new renodx::utils::settings::Setting{
        .key = "shadows",
        .binding = &shader_injection.shadows,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Shadows",
        .section = "Psycho V30",
        .tooltip = "Brightness of dark areas. 1 = unchanged, 2 = much brighter.\n"
                   "Below 0.5 near-black turns black, near 0 the darkest spots turn gray.",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    new renodx::utils::settings::Setting{
        .key = "contrast",
        .binding = &shader_injection.contrast,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Contrast",
        .section = "Psycho V30",
        .tooltip = "Contrast around mid gray: higher = darker shadows, brighter highlights. 1 = unchanged.",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    new renodx::utils::settings::Setting{
        .key = "cone_response_exponent",
        .binding = &shader_injection.cone_response_exponent,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Cone Response Exponent",
        .section = "Psycho V30",
        .tooltip = "A second Contrast that changes the colors too: higher = stronger colors. 1 = unchanged.",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    new renodx::utils::settings::Setting{
        .key = "hue_shift",
        .binding = &shader_injection.hue_shift,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Highlight Hue Shift",
        .section = "Psycho V30",
        .tooltip = "Hue shift of bright highlights, like SDR: fire and explosions turn orange/yellow instead of pink/red.\n0 = none, 1 = PsychoV30 default, 2 = full.",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    // PsychoV31 ///////////////////////////////////////////////////////////////////////////////////
    v31_slider("v31_exposure", &shader_injection.v31_exposure, "Exposure",
               "Brightness of the whole picture, before bright parts are fitted to Peak. 1 = unchanged, 0 = black."),
    v31_slider("v31_highlights", &shader_injection.v31_highlights, "Highlights",
               "Brightness of bright areas, the brightest change the most. 1 = unchanged.\n"
               "0 = down to a quarter, 2 = up to four times (never above Peak)."),
    v31_slider("v31_shadows", &shader_injection.v31_shadows, "Shadows",
               "Brightness of dark areas, the darkest change the most. 1 = unchanged.\n"
               "0 = down to a quarter, 2 = up to four times brighter."),
    v31_slider("v31_contrast", &shader_injection.v31_contrast, "Contrast",
               "Contrast around mid gray: higher = darker shadows, brighter highlights. 1 = PsychoV31's own."),
    v31_slider("v31_highlight_contrast", &shader_injection.v31_highlight_contrast, "Highlight Contrast",
               "Contrast above mid gray. 1 = PsychoV31's own."),
    v31_slider("v31_shadow_contrast", &shader_injection.v31_shadow_contrast, "Shadow Contrast",
               "Contrast below mid gray. 1 = PsychoV31's own."),
    new renodx::utils::settings::Setting{
        .key = "v31_flare",
        .binding = &shader_injection.v31_flare,
        .default_value = 0.f,
        .label = "Flare",
        .section = "PsychoV31",
        .tooltip = "Deepens the darkest shadows. 0 = off.",
        .max = 1.f,
        .format = "%.2f",
        .is_enabled = IsPsychoV31Mode,
        .parse = [](float value) { return std::pow(value, 5.f); },
        .is_visible = IsPsychoV31Mode,
    },
    v31_slider("v31_saturation", &shader_injection.v31_saturation, "Saturation / Purity",
               "Strength of the colors. 0 = black and white, 1 = PsychoV31's own, 2 = strongest."),
    v31_slider("v31_dechroma", &shader_injection.v31_dechroma, "Dechroma",
               "Very bright colors fade toward white, as if overexposed. 0 = off.", 1.f, 0.f),
    v31_slider("v31_roll_off", &shader_injection.v31_roll_off, "Highlight Roll-off",
               "How soon highlights start to compress toward Peak. 0 = latest, 1 = default, 2 = soonest."),
    v31_slider("v31_gamut_compression", &shader_injection.v31_gamut_compression, "Gamut Compression",
               "Pulls colors outside the color space of the row below back inside it.\n"
               "0 = off (the display clips them), 1 = full (default).",
               1.f, 1.f),
    new renodx::utils::settings::Setting{
        .key = "v31_gamut_compression_mode",
        .binding = &shader_injection.v31_gamut_compression_mode,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 1.f,
        .label = "Gamut Compression Mode",
        .section = "PsychoV31",
        .tooltip = "The color space colors are fitted into.\n"
                   "BT.2020: the whole HDR signal (default).\n"
                   "Display P3: what most HDR monitors and TVs show. BT.709: SDR colors, always so with Output SDR.",
        .labels = {"BT.709", "BT.2020", "Display P3"},
        .is_enabled = [] { return IsPsychoV31Mode() && IsHdrOutput(); },
        // PsychoV31's modes: 0 BT.709, 1 BT.2020, 3 Display P3.
        .parse = [](float value) { return (value == 2.f ? 3.f : value); },
        .is_visible = IsPsychoV31Mode,
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::TEXT,
        .label = "Fire too pink, too orange or too pale? Change the settings below.",
        .section = "PsychoV31",
        .is_visible = IsPsychoV31Mode,
    },
    v31_slider("v31_highlight_saturation", &shader_injection.v31_highlight_saturation, "Highlight Saturation",
               "Saturation of bright colors. 0 = less, 1 = PsychoV31's own, 2 = more. Default 0.70.", 2.f, 0.7f),
    v31_slider("v31_highlight_hue_shift", &shader_injection.v31_highlight_hue_shift, "Highlight Hue Shift",
               "Bright colors take the SDR image's hues: fire more orange / yellow, less pink.\n"
               "0 = off, 1 = SDR hues. Default 0.04.",
               1.f, 0.04f),
    v31_slider("v31_highlight_saturation_shift", &shader_injection.v31_highlight_saturation_shift,
               "Highlight Saturation Shift",
               "Gives bright colors the saturation of the SDR image (fire cores less pale and pink).\n"
               "0 = off (default), 1 = SDR's.",
               1.f, 0.f),

    new renodx::utils::settings::Setting{
        .key = "bloom",
        .binding = &shader_injection.bloom,
        .default_value = 1.f,
        .label = "Bloom",
        .section = "Extra",
        .tooltip = "The glow around bright things. 0 = off, 1 = the game's, 2 = twice as strong.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "lensflare",
        .binding = &shader_injection.lensflare,
        .default_value = 1.f,
        .label = "Lensflare",
        .section = "Extra",
        .tooltip = "Brightness of the sun's lens flares. 0 = off, 1 = the game's.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "vignette",
        .binding = &shader_injection.vignette,
        .default_value = 1.f,
        .label = "Vignette",
        .section = "Extra",
        .tooltip = "Darker screen edges around sun flares (the game's lens vignette). 0 = off.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
        // The 64-bit game never draws its vignette. The row stays: its load gives the shaders the game's 1.
        .is_visible = [] { return !ATTILA64; },
    },
    new renodx::utils::settings::Setting{
        .key = "dof",
        .binding = &shader_injection.dof,
        .default_value = 1.f,
        .label = "Depth of Field",
        .section = "Extra",
        .tooltip = "How strong the game's Depth of Field blurs. 0 = no blur, 1 = the game's.\n"
                   "Needs in-game Depth of Field on.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "distortion",
        .binding = &shader_injection.uvdistort,
        .default_value = 1.f,
        .label = "Distortion",
        .section = "Extra",
        .tooltip = "How strong the game's heat haze bends the picture. 0 = none, 1 = the game's.\n"
                   "Needs in-game Distortion on.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "fog_strength",
        .binding = &shader_injection.fog_strength,
        .default_value = 1.f,
        .label = "Fog Strength",
        .section = "Extra",
        .tooltip = "How dense the game's fog and haze are. 0 = none, 1 = the game's, 2 = twice as dense.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "sky_smooth_strength",
        .binding = &shader_injection.sky_smooth_strength,
        .default_value = 1.f,
        .label = "Fog & Sky Smoothing Strength",
        .section = "Extra",
        .tooltip = "How wide Fog & Sky Smoothing below reaches. 1 = default.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
        .is_enabled = [] { return shader_injection.sky_smooth != 0.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "sky_smooth",
        .binding = &shader_injection.sky_smooth,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Fog & Sky Smoothing",
        .section = "Extra",
        .tooltip = "Removes the vertical lines and blocks the game's low-resolution sky leaves in thick fog.\n"
                   "Higher: smoother, a little heavier.",
        .labels = {"Off", "Low", "Medium", "High"},
    },
    new renodx::utils::settings::Setting{
        .key = "video_autohdr",
        .binding = &shader_injection.video_autohdr,
        .default_value = 0.f,
        .label = "Video AutoHDR",
        .section = "Extra",
        .tooltip = "Makes the bright parts of the game's (SDR) videos brighter: only what is above mid gray,\n"
                   "the brightest the most. 0 = off, 1 = video white reaches Peak.\n"
                   "High values can show banding (see Video Dithering).",
        .min = 0.f,
        .max = 1.f,
        .format = "%.2f",
        .is_enabled = [] { return IsHDRMode() && IsHdrOutput(); },
    },
    new renodx::utils::settings::Setting{
        .key = "video_dithering",
        .binding = &shader_injection.video_dithering,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 1.f,
        .label = "Video Dithering",
        .section = "Extra",
        .tooltip = "Fine noise that hides banding in the brightened videos.\n"
                   "Only with Video AutoHDR above 0.",
        .labels = {"Off", "On"},
        .is_enabled = [] { return IsHDRMode() && IsHdrOutput() && shader_injection.video_autohdr > 0.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "game_mid_tones",
        .binding = &shader_injection.game_mid_tones,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Game's Own Mid Tones (Experimental)",
        .section = "Extra (Experimental)",
        .tooltip = "Keeps the game's own contrast and colors in mid tones; without it they are a little off in some weathers.\n"
                   "White walls, snow and bright sky can get a little darker or brighter. The sun and fire stay the same.",
        .labels = {"Off", "On"},
        .is_enabled = IsHDRMode,
    },
    // Auto Exposure //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "auto_exposure_highlight_protection",
        .binding = &shader_injection.auto_exposure_highlight_protection,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.0f,
        .label = "Modded Auto Exposure",
        .section = "Extra (Experimental)",
        .tooltip = "By day, fire, sparks and sun glints darken the whole picture less. Nothing gets darker.\n"
                   "Views without much sky get up to about twice as bright. Nights with fire look the same as with Off.",
        .labels = {"Off (Game's)", "On"},
    },
    // VFX //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "vfx_base_brightness",
        .binding = &shader_injection.vfxbasebrightness,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "VFX Brightness: Flame, Dust, Clouds & Smoke",
        .section = "Extra (Experimental)",
        .tooltip = "Brightness of fire, smoke, dust and clouds. 1 = the game's; the Recommended buttons use 1 to 4.4.",
        .min = 1.0f,
        .max = 30.0f,
        .format = "%.1f",
    },
        new renodx::utils::settings::Setting{
        .key = "vfxweather",
        .binding = &shader_injection.vfxweather,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "VFX Brightness: Blood Splash & desert storm & Fog",
        .section = "Extra (Experimental)",
        .tooltip = "Brightness of blood splashes and of the fog around the camera in snowstorms and sandstorms.\n"
                   "1 = the game's. Recommended in storms and fog: 0.5 to 0.7.",
        .min = 0.01f,
        .max = 30.0f,
        .format = "%.2f",
    },
        new renodx::utils::settings::Setting{
        .key = "vfxsnow",
        .binding = &shader_injection.vfxsnow,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "VFX Brightness: Snowflakes, Rain & Fire Sparks",
        .section = "Extra (Experimental)",
        .tooltip = "Brightness of falling snow, rain and fire sparks. 1 = the game's. Recommended: 5 at most.",
        .min = 0.01f,
        .max = 30.0f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "some_indicators",
        .binding = &shader_injection.someindicators,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Unit/Building Indicator Brightness",
        .section = "Extra (Experimental)",
        .tooltip = "Brightness of the markers on units and buildings. 0 = none, 1 = the game's.\n"
                   "Lower it when they glare at night. Not in Rendering Mode SDR.",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.1f",
        .is_enabled = IsHDRMode,
    },
    new renodx::utils::settings::Setting{
        .key = "sky_deband",
        .binding = &shader_injection.sky_deband,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Sky Debanding",
        .section = "Extra (Experimental)",
        .tooltip = "Smooths the sky's banding and adds fine dither.\n"
                   "Higher: removes wider bands, softens sky details more.",
        .labels = {"Off", "Low", "Medium", "High"},
    },
    new renodx::utils::settings::Setting{
        .key = "VfxHalfResolution",
        .binding = &twattila::particle_layer::half_resolution_row,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Particle Resolution",
        .section = "Extra (Experimental)",
        .tooltip = "Smoke, fire and dust drawn at half or a quarter of the render's size.\n"
                   "Faster in big fires and smoke, softer smoke. Sparks, rain and snow stay sharp.\n"
                   "Does nothing with in-game MSAA.",
        .labels = {"Full", "Half", "Quarter"},
    },
    new renodx::utils::settings::Setting{
        .key = "VfxFullResolutionEdges",
        .binding = &twattila::particle_layer::edges_row,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Full-Resolution Particle Edges",
        .section = "Extra (Experimental)",
        .tooltip = "Smoke, fire and dust stay sharp against the outlines of units, trees and walls:\n"
                   "drawn at full size there. Small cost.",
        .labels = {"Off", "On"},
        .is_enabled = [] { return twattila::particle_layer::half_resolution_row != 0.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "VfxParticleSmoothing",
        .binding = &twattila::particle_layer::smoothing_row,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Smooth Half-Size Particles",
        .section = "Extra (Experimental)",
        .tooltip = "Smoke, fire and dust at Half or Quarter flicker less, fine smoke looks softer.\n"
                   "Small cost.",
        .labels = {"Off", "On"},
        .is_enabled = [] { return twattila::particle_layer::half_resolution_row != 0.f; },
    },
  };
  twattila::psycho35::InsertBefore(&settings, "PsychoV31", twattila::psycho35::Rows(&shader_injection, IsPsychoV35Mode, HUE_CLIP_DEFAULT));
}

// Graphics (Experimental): the sliders, through the LOD pick (object detail: engine_code's site), Attila's unit hook
// (graphics_hooks.hpp) and engine tweaks (filled in ConfigureAddon).
std::array<tw::engine_tweaks::Option, 4> unit_detail;  // foot soldiers, cavalry, elephants, artillery
float big_battle_fix = 0.f;
// The port's big battle fix: the choice of ANIMATION_PAGE_COUNTS, the animation cache's pages at the next start (the
// engine plugin's animation pages row; 0 = the game's own count).
float animation_pages_row = 0.f;
constexpr std::array<int, 4> ANIMATION_PAGE_COUNTS = {0, 16, 32, 64};
// A count outside the plugin's range would be written, stored by nobody, and keep the restart note up for good.
static_assert(std::ranges::all_of(ANIMATION_PAGE_COUNTS, [](int pages) {
                return pages == 0
                       || (pages >= twattila::attila64_plugin::ANIMATION_PAGES_MIN
                           && pages <= twattila::attila64_plugin::ANIMATION_PAGES_MAX);
              }),
              "every Big Battle Animation Room choice is 0 or a count the engine plugin stores");
float small_soldiers_as_sprites = 0.f;
float sprite_size = 20.f;  // pixels on screen
float ssr_denoiser = 1.f;  // ssr_hiz.hpp: the resolve's history
#if !defined(RENODX_TW_TRACED_GI_FORM)
float path_reflection_occlusion = 1.f;  // Path-Traced Reflection Occlusion (ssr00 / ssr01's reflection_occlusion)
#endif
// The game's sizes x 2^this (graphics_hooks.hpp shadow_map). The port: plugin_block.h INI_SHADOW_MAP_SIZE's numbers.
float shadow_map_size = 0.f;
constexpr float STEADY_SHADOW_MAPS_DEFAULT = 1.f;
float steady_shadow_maps_row = STEADY_SHADOW_MAPS_DEFAULT;  // attila64_plugin\steady_shadows.hpp
float shadow_cascades_row = 0.f;  // Two Shadow Cascades Under Rays (graphics_hooks.hpp shadow_map)
// Whether the rays shadowed the sun (rt_scene::RaysShadowTheSun): this session's answer, until there is one the last
// session's (ReShade.ini [Attila] RaysShadowTheSun). Where they can't run (no helper, no ray tracing), two cascades would be
// all the shadows there are.
bool rays_shadow_the_sun = false;
bool TwoShadowCascades(const twattila::rt_scene::Settings& rt_settings) {
  return shadow_cascades_row != 0.f && rt_settings.shadows_only && rays_shadow_the_sun;
}
// Whether the sun shadow maps are steady ones: where the rays shadow the sun, the maps stay the game's.
bool SteadyShadowMaps(const twattila::rt_scene::Settings& rt_settings) {
  return steady_shadow_maps_row != 0.f && !(rt_settings.shadows_only && rays_shadow_the_sun);
}
float soldiers_out_of_view_row = twattila::soldier_reach::DEFAULT_PLACE;
float faster_torch_light_row = 0.f;
float faster_grass_row = 0.f;
twattila::soldier_reach::State soldier_reach_state;
float shadow_pass_row = (ATTILA64 ? 1.f : 0.f);  // Skip the Game's Shadow Map Work (shadow_pass.hpp)
twattila::feature_settings::SssSliders sss_sliders;
twattila::smoke_map::Sliders smoke_map_sliders;
// The particles' vertex shaders with their cards streamed too (the smoke map draws the game's own picture); Thrones takes the list
// without.
constexpr auto CARD_VERTEX_SHADERS = [] {
  auto shaders = twattila::rt_scene::PARTICLE_VERTEX_SHADERS;
  for (auto& shader : shaders) shader.cards = ATTILA64;
  return shaders;
}();
// DLSS Input: t00 writes linear in every mode. 32-bit has no such row and runs DLSS after the tone mapper: the square root.
twattila::feature_settings::AaSliders aa_sliders = {.dlss_input = (ATTILA64 ? 0.f : 2.f)};
// Ray tracing's (twattila/rt_scene.hpp).
twattila::rt_scene::Sliders rt_sliders;
tw::engine_tweaks::Option dead_units;
tw::engine_tweaks::Option unit_animation;  // shared pose
tw::engine_tweaks::Option facial_animation;
tw::engine_tweaks::Option hand_animation;
tw::engine_tweaks::Option unit_variety;
tw::engine_tweaks::Option footstep_effects;
tw::engine_tweaks::Option object_detail;
tw::engine_tweaks::Option campaign_trees;
tw::engine_tweaks::Option grass_distance;  // graphics_hooks' scrub hooks
tw::engine_tweaks::Option grass_density;
tw::engine_tweaks::Option campaign_plants;
tw::engine_tweaks::Option campaign_props;
tw::engine_tweaks::Option building_detail;
// The port's Building Model Detail Distance: the 64-bit plugin's grass draw for its callers other than the grass cells.
tw::engine_tweaks::Option building_models;
// The port's Soldier Part Detail Distance: the 64-bit plugin's model LOD pick for soldiers' and characters' parts.
tw::engine_tweaks::Option soldier_parts;
// The LOD Caller Trace button: SCALE_CALLER_TRACE for the next present's frame.
std::atomic_bool lod_caller_trace_asked = false;
std::vector<twattila::engine_tests::EngineTest> engine_tests;
// Fast Soldier Culling's value among them, and its places (engine_tweaks.hpp Tweak::three_way).
tw::engine_tweaks::Option* fast_soldier_culling = nullptr;
constexpr float CULLING_GAME = 0.f;
constexpr float CULLING_OFF = 1.f;
// Every engine option above, then the tests' (their addresses fixed once engine_tests is filled).
std::vector<tw::engine_tweaks::Option*> graphics_options;
// The pixel trace's position, % of the screen's width and height.
std::array<float, 2> traced_pixel = {50.f, 50.f};
HMODULE addon_module_handle = nullptr;
// The at-start tests' thread (AttachAddon): done once they are written (or it gave up), stopped at the addon's detach.
std::atomic<bool> at_start_done = false;
std::atomic<bool> at_start_stop = false;

void SyncEarlyLoad() { twattila::engine_tests::SyncEarlyLoad(addon_module_handle, engine_tests); }
renodx::utils::settings::Setting* graphics_status = nullptr;
bool graphics_found = false;
bool graphics_hooks_installed = false;
// ReShade.ini [Attila] DisableGraphics=1: Shadow Map Size locked at the game's: the UI 4K mod changes the same engine code
// (ATN: nothing else needs locking). On without the key (ATN: the UI 4K mod is common).
bool shadow_size_locked = true;
int ui_mod_compatibility = 0;  // its slider: written to ReShade.ini, used from the next start

// The 64-bit port's state (ATTILA64), reset at detach: the loader's probe device and a plugin's test device each attach
// and detach the add-on before the game's device, and a kept image must not hand the next attach their values.
// The APIs whose devices the add-on left alone, one log line each (bit: the API's value >> 12).
std::atomic<uint32_t> stood_down_apis = 0;
// The game's image read at the first present (once).
std::atomic_bool identity_read = false;
// Engine Performance Fix's FrameBridge upscaling and its waving flags as this start has them (read with the image).
std::atomic_bool framebridge_on = false;
std::atomic_bool waving_flags_on = false;
// The add-on set FrameBridge upscaling to Off in settings.txt for the next start (beside this mod's helper). Not reset
// at detach: at most one write per start.
std::atomic_bool framebridge_off_next_start = false;
// The CPU page's start files (Sol's settings.txt, the Engine Performance Fix's heapfix.ini; their owners read them only
// at the game's start): their rows as this start read them (the first present) and as the files are now (read again
// when the page opens and after each write attempt of the page).
struct StartFileRows {
  std::filesystem::path exe_dir;  // empty before the first present: no rows
  std::optional<std::array<uint16_t, 4>> loader_version;
  bool fix_installed = false;  // Sol's perffix_available, or perffix64.dll loaded
  std::vector<twattila::start_files::FileRow> settings_applied;
  std::vector<twattila::start_files::FileRow> fix_applied;
  std::vector<twattila::start_files::FileRow> settings_now;
  std::vector<twattila::start_files::FileRow> fix_now;
  bool fix_file_found = false;
  // The row whose last write failed (its key; empty: none) and its file, until the page opens again.
  bool unsaved_fix = false;
  std::string unsaved_section;
  std::string unsaved_key;
  int drawn_frame = -2;  // the ImGui frame the page last drew the rows in, and when
  std::chrono::steady_clock::time_point drawn_at;
};
struct {
  std::shared_mutex mutex;
  StartFileRows rows;
} start_files_state;
// The loader's present picture (its resource handle) once its clone is on, and its no-upgrade warning (once).
std::atomic<uint64_t> present_picture = 0;
std::atomic_bool picture_warned = false;
// The loader's overlay converted: one line for each target (buffer 0, the picture).
std::atomic_bool buffer_overlay_logged = false;
std::atomic_bool picture_overlay_logged = false;
// Fewer Constant Uploads' on line (once).
std::atomic_bool fewer_constant_uploads_logged = false;
// The page dump's READY-forced variant (TWATTILA_PAGE_DUMP_PLUGIN_READY): every game-code row shown, as if the plugin
// offered each (its driver publishes a READY block, so the notes and RowsOffered read a real one).
#if defined(TWATTILA_PAGE_DUMP_PLUGIN_READY)
constexpr bool PLUGIN_READY_FORCED = true;
#else
constexpr bool PLUGIN_READY_FORCED = false;
#endif

// The rows the 64-bit engine plugin can bring back: its rows (attila64_plugin::Row). TWEAKS: no hook, the engine values
// alone (shown once its option's values are all found). NONE: hidden on the port.
enum class PluginRow : uint8_t {
  PASS_DRAW = twattila::attila64_plugin::ROW_PASS_DRAW,
  CPU_PLACEMENT = twattila::attila64_plugin::ROW_CPU_PLACEMENT,
  BONE_FLUSH = twattila::attila64_plugin::ROW_BONE_FLUSH,
  UNIT_LOD = twattila::attila64_plugin::ROW_UNIT_LOD,
  MODEL_DETAIL = twattila::attila64_plugin::ROW_MODEL_DETAIL,
  SHADOW_MAP = twattila::attila64_plugin::ROW_SHADOW_MAP,
  GRASS = twattila::attila64_plugin::ROW_GRASS,
  CAMPAIGN_TREES = twattila::attila64_plugin::ROW_CAMPAIGN_TREES,
  SPRITES = twattila::attila64_plugin::ROW_SPRITES,
  GAME_CODE = twattila::attila64_plugin::ROW_GAME_CODE,
  PARALLEL_EFFECTS = twattila::attila64_plugin::ROW_PARALLEL_EFFECTS,
  BATTLE_STEP = twattila::attila64_plugin::ROW_BATTLE_STEP,
  CONTACT_SPLIT = twattila::attila64_plugin::ROW_CONTACT_SPLIT,
  SOLDIER_PARTS = twattila::attila64_plugin::ROW_SOLDIER_PARTS,
  HAND_OVER = twattila::attila64_plugin::ROW_HAND_OVER,
  ANIM_PAGES = twattila::attila64_plugin::ROW_ANIM_PAGES,
  SPRITE_SHADOWS = twattila::attila64_plugin::ROW_SPRITE_SHADOWS,
  NODE_CLEARS = twattila::attila64_plugin::ROW_NODE_CLEARS,
  LIST_WARM = twattila::attila64_plugin::ROW_LIST_WARM,
  SOUND_GUARD = twattila::attila64_plugin::ROW_SOUND_GUARD,
  PARTICLE_SUM = twattila::attila64_plugin::ROW_PARTICLE_SUM,
  UNIT_COPY = twattila::attila64_plugin::ROW_UNIT_COPY,
  SOLDIER_RUNS = twattila::attila64_plugin::ROW_SOLDIER_RUNS,
  FORMATION_SORT = twattila::attila64_plugin::ROW_FORMATION_SORT,
  STEP_PIECES_FIRST = twattila::attila64_plugin::ROW_STEP_PIECES_FIRST,
  STEADY_SHADOWS = twattila::attila64_plugin::ROW_STEADY_SHADOWS,
  SOLDIERS_OUT_OF_VIEW = twattila::attila64_plugin::ROW_SOLDIERS_OUT_OF_VIEW,
  TWEAKS = 0xFE,
  NONE = 0xFF,
};

// A row whose reader is the 32-bit game's code (engine tweaks, graphics_hooks, engine_code, the worker pool's users,
// shadow_pass, the shadow map hooks, cpu_sets' thread moves, buffer_pool's ring): by key, or by group for a group of
// buttons. The keyless ones are taken by their pointers in ConfigureAddon.
struct GameCodeRow {
  const char* match = "";
  PluginRow plugin_row = PluginRow::NONE;
};

constexpr std::array<GameCodeRow, 48> GAME_CODE_ROWS = {{
    {.match = "GraphicsUnitDetailSmall", .plugin_row = PluginRow::UNIT_LOD},
    {.match = "GraphicsUnitDetailMedium", .plugin_row = PluginRow::UNIT_LOD},
    {.match = "GraphicsUnitDetailLarge", .plugin_row = PluginRow::UNIT_LOD},
    {.match = "GraphicsUnitDetailHuge", .plugin_row = PluginRow::UNIT_LOD},
    {.match = "GraphicsDeadUnits", .plugin_row = PluginRow::SPRITES},
    {.match = "GraphicsUnitAnimation", .plugin_row = PluginRow::UNIT_LOD},
    {.match = "GraphicsFacialAnimation", .plugin_row = PluginRow::UNIT_LOD},
    {.match = "GraphicsHandAnimation", .plugin_row = PluginRow::UNIT_LOD},
    {.match = "GraphicsUnitVariety", .plugin_row = PluginRow::UNIT_LOD},
    {.match = "GraphicsFootstepEffects", .plugin_row = PluginRow::UNIT_LOD},
    {.match = "GraphicsObjectDetail", .plugin_row = PluginRow::MODEL_DETAIL},
    // The port's only: the plugin offers it only with the model detail row (its hook applies the scale).
    {.match = "GraphicsSoldierPartDetail", .plugin_row = PluginRow::SOLDIER_PARTS},
    {.match = "GraphicsBuildingDetail", .plugin_row = PluginRow::TWEAKS},
    {.match = "GraphicsCampaignDetail", .plugin_row = PluginRow::CAMPAIGN_TREES},
    {.match = "GraphicsCampaignPlants", .plugin_row = PluginRow::TWEAKS},
    {.match = "GraphicsCampaignProps", .plugin_row = PluginRow::TWEAKS},
    // The grass cell row (ROW_GRASS_CELLS) has no row here: it only cuts what the grass row's hooks reach.
    {.match = "GraphicsGrassDistance", .plugin_row = PluginRow::GRASS},
    {.match = "GraphicsGrassDensity", .plugin_row = PluginRow::GRASS},
    // The port's only: the grass row's draw hook reads both (SCALE_OBJECT_LOD, SCALE_CALLER_TRACE).
    {.match = "GraphicsBuildingModelDetail", .plugin_row = PluginRow::GRASS},
    {.match = "lod-caller-trace", .plugin_row = PluginRow::GRASS},
    {.match = "GraphicsShadowMapSize", .plugin_row = PluginRow::SHADOW_MAP},
    {.match = "GraphicsSteadyShadowMaps", .plugin_row = PluginRow::STEADY_SHADOWS},
    {.match = "RayTracingSoldiersOutOfView", .plugin_row = PluginRow::SOLDIERS_OUT_OF_VIEW},
    // The plugin writes the cascade sites of its shadow map row at the next start (ShadowCascades).
    {.match = "RayTracedShadowCascades", .plugin_row = PluginRow::SHADOW_MAP},
    {.match = "GraphicsBigBattleFix"},
    {.match = "GraphicsAnimationPages", .plugin_row = PluginRow::ANIM_PAGES},
    {.match = "GraphicsSmallSoldiersAsSprites", .plugin_row = PluginRow::SPRITES},
    {.match = "GraphicsSpriteSize", .plugin_row = PluginRow::SPRITES},
    {.match = "RayTracedSkipShadowPass", .plugin_row = PluginRow::PASS_DRAW},
    {.match = "FasterGameCpuCode", .plugin_row = PluginRow::GAME_CODE},
    {.match = "FasterRenderLists"},
    {.match = "FasterJobWakeUps"},
    {.match = "FasterEffectPrefetch"},
    // The port's Keep Render Core Free is the plugin's render core (the 32-bit one moves the game's threads itself).
    {.match = "KeepRenderCoreFree", .plugin_row = PluginRow::CPU_PLACEMENT},
    {.match = "FasterEmitterPrefetch"},
    {.match = "FasterParticlePrefetch"},
    {.match = "FasterSweepPrefetch"},
    {.match = "WorkerThreads"},
    {.match = "AnimationRowsWorkers"},
    {.match = "ParallelEffectUpdate"},
    {.match = "ParallelEffectSpawns"},
    // The port's Cached Particle Count is the plugin's particle sum row (the CPU page's row holds this key there).
    {.match = "CachedParticleCount", .plugin_row = PluginRow::PARTICLE_SUM},
    {.match = "DrawRecordingStage"},
    {.match = "DrawRecordingFamilies"},
    {.match = "ParallelInstanceFill"},
    {.match = "FillWithDrawRecording"},
    // Fewer Driver Waits: its ring needs the 32-bit game's single-threaded device; never comes back on the port.
    {.match = "FewerDriverWaits"},
    // The preset buttons, with the Unit Detail rows: on the port they write only the rows shown (ConfigureAddon's
    // port_row_of).
    {.match = "graphics-presets", .plugin_row = PluginRow::UNIT_LOD},
}};

// A game-code row on the port: shown once the 64-bit engine plugin is ready and offers its row (TWEAKS: no row of its
// own; its values decide).
inline bool GameCodeRowShown(PluginRow row) {
  static_assert(twattila::attila64_plugin::ROW_COUNT <= 32, "a row's bit in a 32-bit mask");
  if constexpr (PLUGIN_READY_FORCED) return true;
  if (row == PluginRow::NONE
      || twattila::attila64_plugin_link::Result() != twattila::attila64_plugin_link::Found::READY) {
    return false;
  }
  return row == PluginRow::TWEAKS
         || (twattila::attila64_plugin_link::RowsOffered() & (1u << static_cast<uint32_t>(row))) != 0;
}

// An engine value option on the port: every value of it found by the plugin's lookup (acquire: FindTweaks' values are
// final). A row bound to it shows, and a hook of the same row applies, only then.
inline bool OptionValuesFound(const tw::engine_tweaks::Option& option) {
  return twattila::attila64_plugin_link::TweaksFound()
         && std::ranges::all_of(option.tweaks,
                                [](const tw::engine_tweaks::Tweak& tweak) { return tweak.value != nullptr; });
}

// A game-code row on the port with the engine value option it is bound to (null: no values of its own): shown once the
// plugin offers its row and every value of the option was found.
struct PortRow {
  PluginRow row = PluginRow::NONE;
  const tw::engine_tweaks::Option* option = nullptr;

  bool Shown() const {
    return GameCodeRowShown(row) && (PLUGIN_READY_FORCED || option == nullptr || OptionValuesFound(*option));
  }
};

// The note rows in graphics_status's place on the port, at most one shown: one per final lookup result, READY's two
// split by the block. A v1 block (an older plugin) shows the update note; a v2 block shows the other one while the
// plugin could not turn on an engine option (attila64_plugin_link::OptionsRefused), whether a settings row reads it or
// not.
struct PluginNote {
  twattila::attila64_plugin_link::Found found = twattila::attila64_plugin_link::Found::PENDING;
  bool v1_block = false;  // READY's note for a v1 block
  const char* label = "";
};
constexpr std::array<PluginNote, 9> PLUGIN_NOTES = {{
    {.found = twattila::attila64_plugin_link::Found::NOT_INSTALLED,
     .label = "Engine options: the 64-bit engine plugin is not installed."},
    {.found = twattila::attila64_plugin_link::Found::PLUGINS_OFF,
     .label = "Engine options: plugins are switched off (ATTILA_NO_PLUGINS / ATTILA_PLAIN)."},
    {.found = twattila::attila64_plugin_link::Found::NOT_LOADED,
     .label = "Engine options: the 64-bit engine plugin is in plugins\\ but did not load (attila64_log.txt)."},
    {.found = twattila::attila64_plugin_link::Found::OFF,
     .label = "Engine options: the 64-bit engine plugin is turned off in ReShade.ini."},
    {.found = twattila::attila64_plugin_link::Found::WRONG_GAME,
     .label = "Engine options: the 64-bit engine plugin does not support this game version."},
    {.found = twattila::attila64_plugin_link::Found::WRONG_LOADER,
     .label = "Engine options: the 64-bit engine plugin does not support this loader version."},
    {.found = twattila::attila64_plugin_link::Found::OTHER_VERSION,
     .label = "Engine options: the 64-bit engine plugin does not match this add-on's version."},
    {.found = twattila::attila64_plugin_link::Found::READY, .v1_block = true,
     .label = "Engine options: update the 64-bit engine plugin for more options."},
    {.found = twattila::attila64_plugin_link::Found::READY,
     .label = "Engine options: the 64-bit engine plugin could not turn on every engine option."},
}};

// The core rows' status lines on the port, after the row's prefix ("Battle core: "), by the word's CoreState. Format
// arguments: {0} / {1} logical CPU A / B, {2} the Win32 error (FAILED only). State 0 (not built) hides the rows. The
// battle word never holds the render part's states (their texts close to the plugin's log). The render row passes its
// own error byte (RENDER_ERROR_LARGE: larger, its FAILED line then points at attila64_log.txt).
constexpr std::array<const char*, twattila::attila64_plugin::CORE_STATE_COUNT> CORE_STATE_TEXTS = {
    "",                                                                  // not built
    "on, waiting for a battle",                                          // CORE_WAITING
    "on: logical CPUs {0} + {1} kept free",                              // CORE_ACTIVE
    "not used: no free CPU core with two threads in the largest cache",  // CORE_NO_SMT
    "not used: too few CPU cores for the game",                          // CORE_FEW_CORES
    "not used: more than 64 CPU threads",                                // CORE_UNSUPPORTED
    "stopped: another program changed the game's CPU cores",             // CORE_YIELDED
    "stopped: Windows refused (error {2})",                              // CORE_FAILED
    "not used: no free core next to the battle core",                    // CORE_NO_CORE
    "not used: the render thread has its own CPU rule",                  // CORE_OWN_RULE
    "off in ReShade.ini (RenderCore=0)",                                 // CORE_OFF_INI
    "not used: the render thread was not found, or it ended",            // CORE_NO_THREAD
    "not used: the game draws on another thread",                        // CORE_NOT_RENDER
    "stopped with the battle core",                                      // CORE_WITH_BATTLE
};
static_assert(std::ranges::find(CORE_STATE_TEXTS, nullptr) == CORE_STATE_TEXTS.end(), "a text for every CoreState");

// An engine row's status line on the port, by its lane's EngineState (src: PK8 F1 item 7, one table indexed by
// EngineState). State 0 (not built) hides the row.
using EngineTexts = std::array<const char*, twattila::attila64_plugin::ENGINE_MULTIPLAYER + 1>;
// Faster Battle Step's, after "Battle step: " (the texts PK8 11.1's).
constexpr EngineTexts BATTLE_STEP_TEXTS = {
    "",                                                                           // not built
    "not used yet",                                                               // ENGINE_NOT_USED_YET
    "active",                                                                     // ENGINE_ACTIVE
    "partly (some battle data is new to it: normal speed there)",                 // ENGINE_PARTLY
    "off",                                                                        // ENGINE_OFF
    "off (ini)",                                                                  // ENGINE_OFF_INI
    "off (game code differs: game update or another mod? see attila64_log.txt)",  // ENGINE_CODE_DIFFERS
    // ENGINE_OTHER_MOD: never set (the battle step has no pinned spot).
    "off (another mod changed the game code: Engine Performance Fix update? see attila64_log.txt)",
    "off in multiplayer battles",  // ENGINE_MULTIPLAYER: never set (the hand-over row's only)
};
static_assert(std::ranges::find(BATTLE_STEP_TEXTS, nullptr) == BATTLE_STEP_TEXTS.end(), "a text for every EngineState");
// Multithreaded Collisions', after "Collisions: " (src: PK8 Stage B 14). deviation: from 14's three reason texts
// ("partly (ships: normal speed)", "partly (too few CPU threads)", "partly (very large battle: normal speed)"),
// because lane B has one PARTLY value and no reason (3.7): every PARTLY reads as 14's Rev 2 / Rev 4 text for the log
// reasons, "partly (normal speed)", true for each reason (the original runs those ticks); the reason is in the
// loader's log.
constexpr EngineTexts CONTACT_SPLIT_TEXTS = {
    "",                                                                           // not built
    "not used yet",                                                               // ENGINE_NOT_USED_YET
    "active",                                                                     // ENGINE_ACTIVE
    "partly (normal speed)",                                                      // ENGINE_PARTLY
    "off",                                                                        // ENGINE_OFF
    "off (ini)",                                                                  // ENGINE_OFF_INI
    "off (game code differs: game update or another mod? see attila64_log.txt)",  // ENGINE_CODE_DIFFERS
    // ENGINE_OTHER_MOD
    "off (another mod changed the game code: Engine Performance Fix update? see attila64_log.txt)",
    "off in multiplayer battles",  // ENGINE_MULTIPLAYER: never set (the hand-over row's only)
};
static_assert(std::ranges::find(CONTACT_SPLIT_TEXTS, nullptr) == CONTACT_SPLIT_TEXTS.end(),
              "a text for every EngineState");
// Battle Hand-over's, after "Hand-over: " (src: p8.md 8.3, pkge_design.md 8.3 R6 "off in multiplayer"; deviation:
// "battles" added, because the plugin sets the lane per battle).
constexpr EngineTexts HAND_OVER_TEXTS = {
    "",                                                                           // not built
    "not used yet",                                                               // ENGINE_NOT_USED_YET
    "active",                                                                     // ENGINE_ACTIVE
    "partly (normal speed)",                                                      // ENGINE_PARTLY: never set
    "off",                                                                        // ENGINE_OFF
    "off (ini)",                                                                  // ENGINE_OFF_INI
    "off (game code differs: game update or another mod? see attila64_log.txt)",  // ENGINE_CODE_DIFFERS
    // ENGINE_OTHER_MOD: never set (the hand-over row has no pinned spot).
    "off (another mod changed the game code: Engine Performance Fix update? see attila64_log.txt)",
    "off in multiplayer battles",  // ENGINE_MULTIPLAYER
};
static_assert(std::ranges::find(HAND_OVER_TEXTS, nullptr) == HAND_OVER_TEXTS.end(), "a text for every EngineState");

// Ambient Occlusion Visibility Bitmask (twattila/ao_pass.hpp): the addon's own shader in place of the game's AO
// pass (whose replacement is the game's code only).
constexpr std::array<twattila::ao_pass::AmbientOcclusionDraw, 1> AO_DRAWS = {{
    {.shader_hash = 0xBD389EF1, .bitmask = __ao_bitmask, .sky = __ao_bitmask_sky, .upsample = __ao_upsample,
     .resolve = __ao_resolve, .denoise = __ao_denoise, .blurs = {0xB4026AF2, 0x6203C824},  // ssao00, blur_x, blur_y
     .frame_offset = offsetof(ShaderInjectData, ssao_frame)},
}};
// The same shaders at the sun draws in the frames without that pass (twattila/ao_at_sun.hpp: the in-game SSAO off, every graphics
// preset's but the top one): the field of view and the resolution, ssao00's own constants, from the camera (the same bits in the
// 12 frame recordings of 2026-12-04 and 12-13).
constexpr std::array<uint32_t, 1> GAME_AO_PASSES = {0xBD389EF1};
constexpr twattila::ao_pass::AmbientOcclusionDraw AO_AT_SUN_DRAW = {
    .bitmask = __ao_at_sun_bitmask, .sky = __ao_at_sun_bitmask_sky, .upsample = __ao_at_sun_upsample, .resolve = __ao_at_sun_resolve,
    .denoise = __ao_at_sun_denoise, .frame_offset = offsetof(ShaderInjectData, ssao_frame)};
// The AO's readers after the sun draws (twattila/ao_readers.hpp): the environment pass's builds (ssr*), s_ssao at t7. Under the
// game's MSAA (its *_ms builds) neither is drawn.
constexpr std::array<twattila::ao_readers::AoReader, 6> AO_READERS = {{
    {.shader_hash = 0x485F33D7, .ao_slot = 7}, {.shader_hash = 0x66006BEA, .ao_slot = 7}, {.shader_hash = 0x8E734BAA, .ao_slot = 7},
    {.shader_hash = 0x0AC579F6, .ao_slot = 7}, {.shader_hash = 0x47D75349, .ao_slot = 7}, {.shader_hash = 0xC8BD2B2F, .ao_slot = 7},
}};
// The Graphics page's texts, the ambient occlusion's its own: no method but the game's needs the in-game SSAO (Thrones of
// Britannia shows ATTILA_TEXTS).
constexpr twattila::graphics_page::Texts PAGE_TEXTS = [] {
  twattila::graphics_page::Texts texts = twattila::graphics_page::ATTILA_TEXTS;
  texts.ao_tooltip = "Soft shadows in corners and where objects meet the ground.\n"
                     "Game's SSAO: the in-game setting's. Everything counts as solid, so soldiers and trees get dark halos.\n"
                     "GT-VBAO (Ground Truth AO with a visibility bitmask): objects have a thickness, so light gets behind\n"
                     "thin ones. With in-game MSAA it needs in-game SSAO on.\n"
                     "RTAO: from rays through the scene, in place of both. Needs an upscaler.\n"
#if defined(RENODX_TW_TRACED_GI_FORM)
                     "From Global Illumination: its rays bring the sky's light in place of the game's flat ambient light, so\n"
                     "corners are dark by themselves. Always so while it is ray-traced or path-traced. Needs an upscaler.";
#else
                     "ReSTIR GI: Global Illumination's paths bring the sky's light in place of the game's ambient;\n"
                     "turns it on below. Needs an upscaler.";
#endif
#if defined(RENODX_TW_TRACED_GI_FORM)
  texts.reflections_tooltip =
      "Reflections on water, armour and metal. Need in-game Screen Space Reflections on.\n"
      "Game's SSR: the original. NVIDIA SSR: rough things reflect softly, smooth ones sharply.\n"
      "AMD FidelityFX: steadied over frames.\n"
      "DXR: from rays, also what is off screen or hidden. With Smoke Shadows on, smoke shows in them too, fire in smooth ones.\n"
      "DXR's sky takes about 100 MB of video memory in battle, 200 MB on the campaign map. Needs an upscaler.";
  texts.reflections_middle_label = "NVIDIA SSR";
  texts.effects_at_output_tooltip =
      "While the upscaler renders below 100%, ambient occlusion, GT-VBGI, reflections and shadow softness keep their\n"
      "100% detail. Looks better, can cost some performance. Ray-traced Light Bounce: its own Resolution.";
  texts.ao_paths_label = "From Global Illumination";
  texts.no_rays_tooltip = "Bend Screen-Space Shadows (Length 480), NVIDIA SSR, GT-VBAO and GT-VBGI at their Recommended\n"
                          "settings. The rest of this page at its default.";
#endif
  return texts;
}();

// The Dawnless Days (TDD 1.1.x: its shader pack tdd_pack1_main v1.1.0) rebuilds these game shaders. Ours apply to its
// builds as to the game's: the same logic, or logic our hooks don't copy (they patch, name or mark its draws; TDD's
// change stays in effect). tools/tw/round_notes/mod_shaders/tdd_shaders.md. Its old ocean vertex shader is no twin: its
// own MOTION_SHADERS row (0xF80C6EEE, the motion_*ocean_tdd shaders). A TDD release with other shader bytes needs this
// table, that row and the ocean's check again. Every module registers each twin row on its own.
struct ShaderTwin {
  uint32_t game = 0;
  uint32_t twin = 0;
};
constexpr std::array<ShaderTwin, 38> TDD_TWINS = {{
    // weightedcommon vs30_main, main_4_bones, main_dismember, main_4_bones_dismember (shader models 3, 4.1)
    {.game = 0x5F9CD405, .twin = 0xDC9FBA4A},
    {.game = 0x0ECFE74C, .twin = 0x76682C60},
    {.game = 0xDAC80ECC, .twin = 0x0D8C2A96},
    {.game = 0xC2AA8FDA, .twin = 0x61DED001},
    {.game = 0xA691CFF4, .twin = 0x25839CC5},
    {.game = 0x372628AB, .twin = 0xFF473BE8},
    {.game = 0xEA1AEB0E, .twin = 0xC9F9DBA5},
    {.game = 0x31B66A15, .twin = 0x65C0AE28},
    // rigidterrain geom new / old, custom geom (mat) (shader models 3, 4.1)
    {.game = 0x51FCE4CC, .twin = 0x289AC6F1},
    {.game = 0x2FF76986, .twin = 0x958620C8},
    {.game = 0x6ECB6C09, .twin = 0xBFD9331A},
    {.game = 0x28399869, .twin = 0xC56F019B},
    {.game = 0x6A0D0455, .twin = 0x44EBD517},
    {.game = 0xD8DA0B13, .twin = 0xBC15D489},
    {.game = 0x829CDC4F, .twin = 0x0BF40414},
    {.game = 0xF1C6020E, .twin = 0x7E9E7121},
    {.game = 0xC1B5C13E, .twin = 0x2860172D},  // shroud_plane vs30_shroud_main
    // rigidtreebillboard vs30_main (shader models 3, 4.1, 5)
    {.game = 0x4D50E1C7, .twin = 0x17ABBE84},
    {.game = 0x398BD3DF, .twin = 0x235B26C7},
    {.game = 0xB2585ABA, .twin = 0x5818842F},
    {.game = 0xED1DF335, .twin = 0xAAE52888},  // rigidstandard ps30_gbuffer_alpha_test (capture-point flag)
    {.game = 0xB386A8BC, .twin = 0x16390F4F},  // shadow_map_depth_buffer_analysis ps30_downsize_store_data
    // rigidgrass(wet): gbuffer_no_clip, gbuffer, gbuffer_ms, forward_lit_oit, forward_lit_aoit (grass_fade.hpp's order)
    {.game = 0x7B0FF908, .twin = 0xA196A465},
    {.game = 0x39F985CD, .twin = 0x23A8968D},
    {.game = 0x57591D38, .twin = 0xF348EED4},
    {.game = 0x9FA74069, .twin = 0x0C375991},
    {.game = 0x0F7F49E2, .twin = 0x89A78CBE},
    {.game = 0x1BDE4E9D, .twin = 0x305C940C},
    {.game = 0x5ADA3882, .twin = 0x32E0182A},
    {.game = 0x88D39D8E, .twin = 0x50138B9D},
    {.game = 0x50F6A618, .twin = 0x99808ED0},
    {.game = 0x10FB512C, .twin = 0x153497D2},
    {.game = 0x88CBA801, .twin = 0x348F6F8C},
    {.game = 0x8CE99E1F, .twin = 0x10109427},
    {.game = 0xF2C2DE70, .twin = 0xF411ABD8},
    // rigidui3dalphashared ps30_alpha_blend_3dui_dynamic_hdr (shader models 3, 4.1, 5)
    {.game = 0x274B8CD1, .twin = 0xE9A5753D},
    {.game = 0x0124E91B, .twin = 0xAA201AB1},
    {.game = 0xAFA39BBE, .twin = 0x0AF71080},
}};

// No hash twice in `rows` (HASH: the rows' hash member, or the row itself).
template <auto HASH = std::identity{}, typename Row, size_t N>
consteval bool DistinctHashes(const std::array<Row, N>& rows) {
  std::array<uint32_t, N> hashes = {};
  std::ranges::transform(rows, hashes.begin(), HASH);
  std::ranges::sort(hashes);
  return std::ranges::adjacent_find(hashes) == hashes.end();
}

// `game_rows`, then each row whose hash (HASH as DistinctHashes') has a twin in TDD_TWINS again with the twin's hash.
// TWIN_COUNT: how many rows get one. A stale count, or a hash twice in the result (a twin among the game rows), fails
// the build.
template <size_t TWIN_COUNT, auto HASH = std::identity{}, typename Row, size_t N>
consteval std::array<Row, N + TWIN_COUNT> WithTwins(const std::array<Row, N>& game_rows) {
  std::array<Row, N + TWIN_COUNT> rows = {};
  std::ranges::copy(game_rows, rows.begin());
  size_t count = N;
  for (Row row : game_rows) {
    auto& hash = std::invoke(HASH, row);
    const auto twin = std::ranges::find(TDD_TWINS, hash, &ShaderTwin::game);
    if (twin == TDD_TWINS.end()) continue;
    if (count == rows.size()) throw "WithTwins: more rows with a twin than TWIN_COUNT";
    hash = twin->twin;
    rows[count++] = row;
  }
  if (count != rows.size()) throw "WithTwins: fewer rows with a twin than TWIN_COUNT";
  if (!DistinctHashes<HASH>(rows)) throw "WithTwins: a hash twice";
  return rows;
}

// Light Bounce (twattila/light_bounce.hpp): directionallight.hlsl ps30 slm / slm_reflection (standard) and
// skinlm, every shadow method, with the camera at b0 and the G-buffer at t0-t3.
// The game's passes that read render-size textures at the display's size (texture slots), below 100%, and the
// half-size passes drawn whole (their readers: view_share::WHOLE_TEXTURES).
// The overlays' readers: the selection indicators (indicator.hlsl main_to_overlay) and the colour overlays are drawn by
// the main camera into display-sized targets, so below 100% into their render share; the ocean projects their uv in its
// vertex shader, the sun (slm) through directional_light_PS.g_overlay_view_projection and the campaign's sea through its
// vertex shader: no camera chain view_share finds. Their region reads take the share only while the overlay is
// display-sized or a halving (the campaign's map-sized overlay, the battles' 1 x 1 stand-in: as at 100%). Whole-dump census:
// tools/tw/round_notes/bugs_1117/bug4_census.py (DEBUG44 (f): ships' selection as stripes at DLSS Performance).
constexpr auto RENDER_SCALE_READS = WithTwins<1, &twattila::view_share::RegionRead::shader_hash>(
    std::array<twattila::view_share::RegionRead, 50>{{
    {.shader_hash = 0x781681E4, .slots = 0b1},   // luma / bloom downsample
    {.shader_hash = 0xB386A8BC, .slots = 0b11},  // shadow depth analysis
    {.shader_hash = 0xB4026AF2, .slots = 0b11, .whole = true},  // AO blur_x
    {.shader_hash = 0x6203C824, .slots = 0b10, .whole = true},  // AO blur_y
    {.shader_hash = 0x820D451B, .slots = 0b11, .whole = true},  // water refraction (3 channels)
    {.shader_hash = 0x25944B2D, .slots = 0b1, .whole = true},   // water refraction (4 channels)
    // ocean.hlsl: colour_overlay_texture and ui_colour_overlay_texture.
    {.shader_hash = 0x108F6C71, .slots = 0b11000000},   // hardware_gather_5_0 ocean ps30_main_medium
    {.shader_hash = 0x18FF7787, .slots = 0b11000000},   // hardware_gather_4_1 ocean ps30_main_high
    {.shader_hash = 0x1F407A91, .slots = 0b110000000},  // hardware_pcf ocean ps30_main_high
    {.shader_hash = 0x2BD79C89, .slots = 0b110000000},  // hardware_fetch4 ocean ps30_main_high
    {.shader_hash = 0x2BD86A89, .slots = 0b11000000},   // hardware_gather_5_0 ocean ps30_main_high
    {.shader_hash = 0x301DB1B5, .slots = 0b11000000},   // hardware_gather_5_0 ocean ps30_main_low
    {.shader_hash = 0x333ECE21, .slots = 0b11000000},   // hardware_gather_4_1 ocean ps30_main_low
    {.shader_hash = 0x33758F15, .slots = 0b11000000},   // hardware_fetch4 ocean ps30_main_low
    {.shader_hash = 0x6583F5D8, .slots = 0b11000000},   // hardware_fetch4 ocean ps30_main_medium
    {.shader_hash = 0xBEFDC3F9, .slots = 0b11000000},   // hardware_gather_4_1 ocean ps30_main_medium
    {.shader_hash = 0xE31E1F10, .slots = 0b110000000},  // software ocean ps30_main_high
    // directionallight.hlsl slm: s_overlay.
    {.shader_hash = 0x32539E8C, .slots = 0b100},       // hardware_gather_5_0 ps41_slm_highdef_ms
    {.shader_hash = 0x4816852C, .slots = 0b10000000},  // software ps30_slm_highdef
    {.shader_hash = 0x54C48CB4, .slots = 0b1000},      // software ps41_slm_highdef_ms
    {.shader_hash = 0x60D325D6, .slots = 0b100},       // hardware_gather_5_0 ps41_slm_lowdef_ms
    {.shader_hash = 0x66A4E910, .slots = 0b100},       // ps41_slm_highdef_ms
    {.shader_hash = 0x73310E1D, .slots = 0b10000000},  // hardware_fetch4 ps30_slm_lowdef
    {.shader_hash = 0x7B036C94, .slots = 0b1000},      // hardware_pcf ps41_slm_lowdef_ms
    {.shader_hash = 0x837C91EB, .slots = 0b1000000},   // ps30_slm_highdef
    {.shader_hash = 0x95A706E4, .slots = 0b10000000},  // hardware_fetch4 ps30_slm_highdef
    {.shader_hash = 0x9A79AB20, .slots = 0b10000000},  // hardware_pcf ps30_slm_lowdef
    {.shader_hash = 0xB01BD600, .slots = 0b1000000},   // hardware_gather_4_1 ps30_slm_lowdef
    {.shader_hash = 0xB3D8781B, .slots = 0b100},       // ps41_slm_lowdef_ms
    {.shader_hash = 0xB6DA03C5, .slots = 0b1000000},   // hardware_gather_5_0 ps30_slm_lowdef
    {.shader_hash = 0xC64DB947, .slots = 0b1000000},   // hardware_gather_5_0 ps30_slm_highdef
    {.shader_hash = 0xC7E46DDE, .slots = 0b1000},      // hardware_pcf ps41_slm_highdef_ms
    {.shader_hash = 0xCA3AAE00, .slots = 0b1000000},   // ps30_slm_lowdef
    {.shader_hash = 0xCE8427DD, .slots = 0b1000},      // software ps41_slm_lowdef_ms
    {.shader_hash = 0xCF85CE09, .slots = 0b1000},      // hardware_fetch4 ps41_slm_lowdef_ms
    {.shader_hash = 0xDFCD4A25, .slots = 0b1000},      // hardware_fetch4 ps41_slm_highdef_ms
    {.shader_hash = 0xE7BAB48E, .slots = 0b1000000},   // hardware_gather_4_1 ps30_slm_highdef
    {.shader_hash = 0xE86B51A4, .slots = 0b100},       // hardware_gather_4_1 ps41_slm_lowdef_ms
    {.shader_hash = 0xEBFFED86, .slots = 0b100},       // hardware_gather_4_1 ps41_slm_highdef_ms
    {.shader_hash = 0xFAD02810, .slots = 0b10000000},  // software ps30_slm_lowdef
    {.shader_hash = 0xFE8DFAA1, .slots = 0b10000000},  // hardware_pcf ps30_slm_highdef
    // waterplane.hlsl campaign seas: s_overlay.
    {.shader_hash = 0x05A111E1, .slots = 0b100000000},   // hardware_gather_5_0 ps30_campaign_high
    {.shader_hash = 0x370647E9, .slots = 0b100000000},   // hardware_gather_4_1 ps30_campaign_low
    {.shader_hash = 0x450F6992, .slots = 0b100000000},   // hardware_gather_5_0 ps30_campaign_low
    {.shader_hash = 0x82C6EE8B, .slots = 0b100000000},   // hardware_gather_4_1 ps30_campaign_high
    {.shader_hash = 0x875E02F2, .slots = 0b1000000000},  // software ps30_campaign_high
    {.shader_hash = 0xA140EFBA, .slots = 0b100000000},   // hardware_fetch4 ps30_campaign_low
    {.shader_hash = 0xA8168F0C, .slots = 0b1000000000},  // hardware_pcf ps30_campaign_high
    {.shader_hash = 0xE928D4B8, .slots = 0b100000000},   // ps30_campaign_high
    {.shader_hash = 0xF16834C6, .slots = 0b1000000000},  // hardware_fetch4 ps30_campaign_high
}});
// Particles at Half Resolution (twattila/particle_layer.hpp): the light buffer's readers after the particles, where their layer
// goes in: the luma / bloom downsample (the first in the traced frame), else the tone mappers (BuildRuntimeData's replaced ones).
constexpr std::array<uint32_t, 12> PARTICLE_LAYER_READERS = {0x781681E4, 0x8BF6B657, 0x2C8169CA, 0xFEA9F9E2, 0xBA446301, 0xB7FBF3E2,
                                                             0xA2D88FCD, 0xCC79C76F, 0x836B7901, 0xF42FDDC6, 0x95398068, 0x6E20B0EF};
// The upscaler before the tone mapper (anti_aliasing.hpp Settings::before_tone_map): the passes that read the lit scene after
// the particles, the frame's first one first. t00 reads its black and white points from a 1x1 texture that SCENE_POINTS_SHADERS
// wrote last frame; t09 and t10 from the constants they share with the luma passes (hdr_VS_PS).
// Readers of the scene or of what comes from it that are not here, and why:
//   A4AC773F, BC37DEC0, A27C3A75, B35968DC, C9D036B1, 83A1A82D: the depth of field chain. The engine builds it after the tone
//     mapper, from the tone mapper's output, and the 64-bit game's switch for it is always off.
//   76F9F40D: reads the luma pass's 256 x 256 image.
//   C5D13961, 169B6370, 21B5C0B5: a copy, a lens flare and a downsample: none reads the whole scene between the two places.
//   D9123DE1, 83192B6F (MSAA: 7104ADE8, 94EE9A57, 787D82F2): constant tone mappers with their points in cb2 that write the
//     gamma themselves and keep an alpha: only the UI's 3D models are drawn with them, into a target of their own. No
//     upscaler, no HDR row.
//   9C0FC283: the constant tone mappers' bright pass, on the lit scene too. In every trace it is drawn for portraits alone, behind
//     the tone mapper.
//   The multisampled builds: no upscaler under the game's MSAA.
constexpr auto SCENE_READERS = WithTwins<0, &twattila::anti_aliasing::SceneReader::shader_hash>(
    std::array<twattila::anti_aliasing::SceneReader, 4>{{
        {.shader_hash = 0x781681E4, .scene_slot = 0},  // luma / bloom downsample
        {.shader_hash = 0x8BF6B657, .scene_slot = 1, .tone_mapper = true, .points_slot = 0},            // t00
        {.shader_hash = 0x95398068, .scene_slot = 0, .tone_mapper = true, .constant_points = true},     // t09
        {.shader_hash = 0x6E20B0EF, .scene_slot = 0, .tone_mapper = true, .constant_points = true},     // t10
    }});
constexpr auto SCENE_POINTS_SHADERS = WithTwins<0>(std::array<uint32_t, 1>{0x00016F65});
// The materials of the engine's 3D UI layer, which it draws into the lit scene between the first reader above and the tone
// mapper, and the unit indicators' three builds (5775146F, 6A1F6AEE, B3283044), in case that layer draws them too: nothing is
// drawn there in 499 frame traces. anti_aliasing.hpp OnLateSceneDraw.
constexpr auto SCENE_LATE_DRAWS = WithTwins<3>(std::array<uint32_t, 12>{
    0x0124E91B, 0x02EAFEAD, 0x03B081BA, 0x18E61789, 0x274B8CD1, 0x5775146F, 0x6A1F6AEE, 0x9BA9C52B, 0x9BC45B7A, 0xAFA39BBE,
    0xB3283044, 0xD5428B97});
// Drawn into the lit scene after the fog and no see-through layer over a solid surface, so in Ray Reconstruction's picture
// before particles too (anti_aliasing.hpp InstallColorBefore): the sky's clouds and sun, and the overlay with what fades
// [NV: DLSS-RR Integration Guide 310.9.16 3.4.11: some see-through things may be in it; dxvk-remix leaves out what lies in front of the
// first surface, which has the depth and the guides] [OURS OP-658: which draws are that surface: what fades writes the scene's depth
// (298 of 298 recorded)]. One build each in every pack. Left out: the battle's border 12040768, the fire arcs F4604756, the deployment
// border 2EF41A96 and the particles.
// RENODX_TW_TEST_COLOR_BEFORE (tests only): A none of them, B the border and the arcs too, O without the overlay.
std::vector<uint32_t> ColorBeforeDraws() {
  std::array<char, 4> value = {};
  GetEnvironmentVariableA("RENODX_TW_TEST_COLOR_BEFORE", value.data(), static_cast<DWORD>(value.size()));
  std::vector<uint32_t> draws = {0x8B932BEC, 0x9955D7AE, 0x897B04AF};
  switch (value[0]) {
    case 'A': draws.clear(); break;
    case 'B': draws.insert(draws.end(), {0x12040768, 0xF4604756}); break;
    case 'O': draws.pop_back(); break;
    default:  return draws;
  }
  renodx::utils::log::i(std::format("[Total War] Test: RENODX_TW_TEST_COLOR_BEFORE={}: {} shaders drawn again into the picture before particles.",
                                    value[0], draws.size()));
  return draws;
}
// The game's vertex shaders the addon replaces with ones that read the render share below 100% (cb12).
constexpr std::array<uint32_t, 1> RENDER_SCALE_VERTEX_SHADERS = {
    0x7C04E880,  // lens flare: the sun's occlusion counted at the render size (lensflare04)
};
// The game's 3D sprites (sprite.hlsl vertex_3d*: the unit markers) drawn against the scene's depth after the tone
// mapper: the depth stretched to the display's size for them below 100%.
constexpr std::array<uint32_t, 4> FULL_DEPTH_SHADERS = {0x2823783C, 0xF1CA8DC6, 0x59A0821D, 0x23C7B5C0};

// The four shadowless foliage skins (592DA747, D40229F1, 0969A752, B8693711) read the sky sheen's cube at the reflection
// before the cube at the normal: their diffuse ambient is at the second read (screen_space_shadows::PatchAmbient).
// The game's shadows-off sun builds (dx11_sm_3_0 and sm_4_1 _ms without enable_shadows: 837C91EB, CA3AAE00, 592DA747,
// D40229F1, 66A4E910, B3D8781B, 0969A752, B8693711) have no shadow of their own: the rays' and screen-space shadows go on
// their sun colour (SunDraw::shadowless), once on each read of it.
// The skins' other 20 builds put their own shadow on the translucency lobe and then on the whole sum again (DF104626: lobe x s x s):
// the rays' and screen-space shadows go once on the whole of the sun's light instead (SunDraw::whole_light).
// ao_slot: s_ssao of the 24 builds of the main view without the game's MSAA (9ECED7F8 and DCD5E5BA, the water's mirror view, read
// none), a white 1 x 1 with the in-game SSAO off (a frame trace of 2026-12-16).
// diffuse_rule 1: the skin model's 24 (ps30_skinlm_* / ps41_skinlm_*), whose G-buffer colour is no square root (light_bounce.hlsli).
using twattila::light_bounce::AMBIENT_SECOND_CUBE;
constexpr std::array<twattila::light_bounce::SunDraw, 50> LIGHT_BOUNCE_DRAWS = {{
    {.shader_hash = 0x4816852C, .standard = true, .ao_slot = 5, .sky_slot = 6, .overlay_slot = 7, .overlay_sampler_slot = 8, .overlay_constants_slot = 4, .sun_map_slot = 4},
    {.shader_hash = 0x73310E1D, .standard = true, .ao_slot = 5, .sky_slot = 6, .low_definition = true, .overlay_slot = 7, .overlay_sampler_slot = 8, .overlay_constants_slot = 4, .sun_map_slot = 4},
    {.shader_hash = 0x837C91EB, .standard = true, .lighting_slot = 1, .ao_slot = 4, .sky_slot = 5, .shadowless = true, .overlay_slot = 6, .overlay_sampler_slot = 7, .overlay_constants_slot = 3},
    {.shader_hash = 0x95A706E4, .standard = true, .ao_slot = 5, .sky_slot = 6, .overlay_slot = 7, .overlay_sampler_slot = 8, .overlay_constants_slot = 4, .sun_map_slot = 4},
    {.shader_hash = 0x9A79AB20, .standard = true, .ao_slot = 5, .sky_slot = 6, .low_definition = true, .overlay_slot = 7, .overlay_sampler_slot = 8, .overlay_constants_slot = 4, .sun_map_slot = 4},
    {.shader_hash = 0x9ECED7F8, .standard = true, .lighting_slot = 1, .mirror_view = true},
    {.shader_hash = 0xB01BD600, .standard = true, .ao_slot = 4, .sky_slot = 5, .low_definition = true, .overlay_slot = 6, .overlay_sampler_slot = 8, .overlay_constants_slot = 4, .sun_map_slot = 8},
    {.shader_hash = 0xB6DA03C5, .standard = true, .ao_slot = 4, .sky_slot = 5, .low_definition = true, .overlay_slot = 6, .overlay_sampler_slot = 8, .overlay_constants_slot = 4, .sun_map_slot = 8},
    {.shader_hash = 0xC64DB947, .standard = true, .ao_slot = 4, .sky_slot = 5, .overlay_slot = 6, .overlay_sampler_slot = 8, .overlay_constants_slot = 4, .sun_map_slot = 8},
    {.shader_hash = 0xCA3AAE00, .standard = true, .lighting_slot = 1, .ao_slot = 4, .sky_slot = 5, .shadowless = true, .low_definition = true, .overlay_slot = 6, .overlay_sampler_slot = 7, .overlay_constants_slot = 3},
    {.shader_hash = 0xDCD5E5BA, .standard = true, .lighting_slot = 1, .low_definition = true, .mirror_view = true},
    {.shader_hash = 0xE7BAB48E, .standard = true, .ao_slot = 4, .sky_slot = 5, .overlay_slot = 6, .overlay_sampler_slot = 8, .overlay_constants_slot = 4, .sun_map_slot = 8},
    {.shader_hash = 0xFAD02810, .standard = true, .ao_slot = 5, .sky_slot = 6, .low_definition = true, .overlay_slot = 7, .overlay_sampler_slot = 8, .overlay_constants_slot = 4, .sun_map_slot = 4},
    {.shader_hash = 0xFE8DFAA1, .standard = true, .ao_slot = 5, .sky_slot = 6, .overlay_slot = 7, .overlay_sampler_slot = 8, .overlay_constants_slot = 4, .sun_map_slot = 4},
    {.shader_hash = 0x00D1F51E, .ao_slot = 4, .whole_light = true, .diffuse_rule = 1.f},
    {.shader_hash = 0x085807B8, .ao_slot = 4, .whole_light = true, .diffuse_rule = 1.f, .low_definition = true},
    {.shader_hash = 0x23E4B7D8, .ao_slot = 4, .whole_light = true, .diffuse_rule = 1.f, .low_definition = true},
    {.shader_hash = 0x39BCCAB9, .ao_slot = 5, .whole_light = true, .diffuse_rule = 1.f, .low_definition = true},
    {.shader_hash = 0x592DA747, .lighting_slot = 1, .ao_slot = 4, .ambient_final_sites = AMBIENT_SECOND_CUBE, .shadowless = true, .diffuse_rule = 1.f},
    {.shader_hash = 0x6202730B, .ao_slot = 4, .whole_light = true, .diffuse_rule = 1.f},
    {.shader_hash = 0x94E77C68, .ao_slot = 5, .whole_light = true, .diffuse_rule = 1.f, .low_definition = true},
    {.shader_hash = 0xBA04D236, .ao_slot = 5, .whole_light = true, .diffuse_rule = 1.f},
    {.shader_hash = 0xCC911898, .ao_slot = 5, .whole_light = true, .diffuse_rule = 1.f},
    {.shader_hash = 0xD40229F1, .lighting_slot = 1, .ao_slot = 4, .ambient_final_sites = AMBIENT_SECOND_CUBE, .shadowless = true, .diffuse_rule = 1.f, .low_definition = true},
    {.shader_hash = 0xD620D623, .ao_slot = 5, .whole_light = true, .diffuse_rule = 1.f, .low_definition = true},
    {.shader_hash = 0xDF104626, .ao_slot = 5, .whole_light = true, .diffuse_rule = 1.f},
    // The game's MSAA (*_ms; its G-buffer multisampled, the camera as the others').
    {.shader_hash = 0x32539E8C, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .overlay_slot = 2, .overlay_sampler_slot = 4, .overlay_constants_slot = 4, .sun_map_slot = 4},  // slm_highdef
    {.shader_hash = 0x54C48CB4, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .overlay_slot = 3, .overlay_sampler_slot = 4, .overlay_constants_slot = 4, .sun_map_slot = 0},  // slm_highdef
    {.shader_hash = 0x60D325D6, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .low_definition = true, .overlay_slot = 2, .overlay_sampler_slot = 4, .overlay_constants_slot = 4, .sun_map_slot = 4},  // slm_lowdef
    {.shader_hash = 0x66A4E910, .standard = true, .gbuffer_slot = 4, .camera_slot = 0, .lighting_slot = 1, .shadowless = true, .overlay_slot = 2, .overlay_sampler_slot = 3, .overlay_constants_slot = 3},  // slm_highdef
    {.shader_hash = 0x7B036C94, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .low_definition = true, .overlay_slot = 3, .overlay_sampler_slot = 4, .overlay_constants_slot = 4, .sun_map_slot = 0},  // slm_lowdef
    {.shader_hash = 0xB3D8781B, .standard = true, .gbuffer_slot = 4, .camera_slot = 0, .lighting_slot = 1, .shadowless = true, .low_definition = true, .overlay_slot = 2, .overlay_sampler_slot = 3, .overlay_constants_slot = 3},  // slm_lowdef
    {.shader_hash = 0xC7E46DDE, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .overlay_slot = 3, .overlay_sampler_slot = 4, .overlay_constants_slot = 4, .sun_map_slot = 0},  // slm_highdef
    {.shader_hash = 0xCE8427DD, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .low_definition = true, .overlay_slot = 3, .overlay_sampler_slot = 4, .overlay_constants_slot = 4, .sun_map_slot = 0},  // slm_lowdef
    {.shader_hash = 0xCF85CE09, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .low_definition = true, .overlay_slot = 3, .overlay_sampler_slot = 4, .overlay_constants_slot = 4, .sun_map_slot = 0},  // slm_lowdef
    {.shader_hash = 0xDFCD4A25, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .overlay_slot = 3, .overlay_sampler_slot = 4, .overlay_constants_slot = 4, .sun_map_slot = 0},  // slm_highdef
    {.shader_hash = 0xE86B51A4, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .low_definition = true, .overlay_slot = 2, .overlay_sampler_slot = 4, .overlay_constants_slot = 4, .sun_map_slot = 4},  // slm_lowdef
    {.shader_hash = 0xEBFFED86, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .overlay_slot = 2, .overlay_sampler_slot = 4, .overlay_constants_slot = 4, .sun_map_slot = 4},  // slm_highdef
    {.shader_hash = 0x0969A752, .gbuffer_slot = 1, .camera_slot = 0, .lighting_slot = 1, .ambient_final_sites = AMBIENT_SECOND_CUBE, .shadowless = true, .diffuse_rule = 1.f},  // skinlm_highdef
    {.shader_hash = 0x0C1E6AE3, .gbuffer_slot = 2, .camera_slot = 0, .whole_light = true, .diffuse_rule = 1.f, .low_definition = true},  // skinlm_lowdef
    {.shader_hash = 0x1B03A9FA, .gbuffer_slot = 2, .camera_slot = 0, .whole_light = true, .diffuse_rule = 1.f, .low_definition = true},  // skinlm_lowdef
    {.shader_hash = 0x2E104183, .gbuffer_slot = 2, .camera_slot = 0, .whole_light = true, .diffuse_rule = 1.f},  // skinlm_highdef
    {.shader_hash = 0x44519729, .gbuffer_slot = 2, .camera_slot = 0, .whole_light = true, .diffuse_rule = 1.f, .low_definition = true},  // skinlm_lowdef
    {.shader_hash = 0x52252829, .gbuffer_slot = 2, .camera_slot = 0, .whole_light = true, .diffuse_rule = 1.f},  // skinlm_highdef
    {.shader_hash = 0x8414658A, .gbuffer_slot = 2, .camera_slot = 0, .whole_light = true, .diffuse_rule = 1.f},  // skinlm_highdef
    {.shader_hash = 0x8D6F220D, .gbuffer_slot = 2, .camera_slot = 0, .whole_light = true, .diffuse_rule = 1.f},  // skinlm_highdef
    {.shader_hash = 0xB0B816EB, .gbuffer_slot = 2, .camera_slot = 0, .whole_light = true, .diffuse_rule = 1.f, .low_definition = true},  // skinlm_lowdef
    {.shader_hash = 0xB5D97BD8, .gbuffer_slot = 2, .camera_slot = 0, .whole_light = true, .diffuse_rule = 1.f, .low_definition = true},  // skinlm_lowdef
    {.shader_hash = 0xB8693711, .gbuffer_slot = 1, .camera_slot = 0, .lighting_slot = 1, .ambient_final_sites = AMBIENT_SECOND_CUBE, .shadowless = true, .diffuse_rule = 1.f, .low_definition = true},  // skinlm_lowdef
    {.shader_hash = 0xCE41C3F9, .gbuffer_slot = 2, .camera_slot = 0, .whole_light = true, .diffuse_rule = 1.f},  // skinlm_highdef
}};

// DLAA's object motion (twattila/anti_aliasing.hpp): the swaying main-pass vertex shaders (grass, leaves, branches at
// shader models 3, 4.1 and 5; the grass's are the addon's own grass00 / grass01; the old ocean's waves), the units'
// (weightedcommon.hlsl vs30_main / main_4_bones, with or without dismemberment, shader models 3 and 4.1), the rigid
// objects' (rigidcommon at shader models 3 and 4.1, textureblend with and without wind), the deformed meshes' (cloth,
// sails, sail symbols, ropes) and the ocean's (ocean2: deep, shallow, coast; their displacement textures' slots), and
// their motion versions (rigid: and records; deformed: and captures), which say whether a motion is known and find a rigid
// object's past by its place (motion_past.hlsli).
using twattila::anti_aliasing::MotionKind;
constexpr auto MOTION_SHADERS = WithTwins<8, &twattila::anti_aliasing::MotionShader::hash>(
    std::array<twattila::anti_aliasing::MotionShader, 35>{{
    {.hash = 0xF3741248, .motion_shader = __motion_grass00_past, .draw_shader = __motion_draw_grass00_past},
    {.hash = 0x01FA9CDE, .motion_shader = __motion_grass01_past, .draw_shader = __motion_draw_grass01_past},
    {.hash = 0x46C616F0, .motion_shader = __motion_leaf_sm3_past, .draw_shader = __motion_draw_leaf_sm3_past},
    {.hash = 0x5B880546, .motion_shader = __motion_leaf_sm41_past, .draw_shader = __motion_draw_leaf_sm41_past},
    {.hash = 0xCABCB9D1, .motion_shader = __motion_leaf_sm5_past, .draw_shader = __motion_draw_leaf_sm5_past},
    {.hash = 0x77B993FD, .motion_shader = __motion_branch_sm3_past, .draw_shader = __motion_draw_branch_sm3_past},
    {.hash = 0xB8C3E83D, .motion_shader = __motion_branch_sm41_past, .draw_shader = __motion_draw_branch_sm41_past},
    {.hash = 0x6EEF4062, .motion_shader = __motion_branch_sm5_past, .draw_shader = __motion_draw_branch_sm5_past},
    {.hash = 0x5F9CD405, .motion_shader = __motion_unit_sm3_past, .kind = MotionKind::UNIT, .record_shader = __motion_unit_point, .draw_shader = __motion_draw_unit_sm3_past},
    {.hash = 0x0ECFE74C, .motion_shader = __motion_unit_4_bones_sm3_past, .kind = MotionKind::UNIT, .record_shader = __motion_unit_point_4_bones, .draw_shader = __motion_draw_unit_4_bones_sm3_past},
    {.hash = 0xDAC80ECC, .motion_shader = __motion_unit_dismember_sm3_past, .kind = MotionKind::UNIT, .record_shader = __motion_unit_point, .draw_shader = __motion_draw_unit_dismember_sm3_past},
    {.hash = 0xC2AA8FDA, .motion_shader = __motion_unit_4_bones_dismember_sm3_past, .kind = MotionKind::UNIT, .record_shader = __motion_unit_point_4_bones, .draw_shader = __motion_draw_unit_4_bones_dismember_sm3_past},
    {.hash = 0xA691CFF4, .motion_shader = __motion_unit_sm41_past, .kind = MotionKind::UNIT, .record_shader = __motion_unit_point, .draw_shader = __motion_draw_unit_sm41_past},
    {.hash = 0x372628AB, .motion_shader = __motion_unit_4_bones_sm41_past, .kind = MotionKind::UNIT, .record_shader = __motion_unit_point_4_bones, .draw_shader = __motion_draw_unit_4_bones_sm41_past},
    {.hash = 0xEA1AEB0E, .motion_shader = __motion_unit_dismember_sm41_past, .kind = MotionKind::UNIT, .record_shader = __motion_unit_point, .draw_shader = __motion_draw_unit_dismember_sm41_past},
    {.hash = 0x31B66A15, .motion_shader = __motion_unit_4_bones_dismember_sm41_past, .kind = MotionKind::UNIT, .record_shader = __motion_unit_point_4_bones, .draw_shader = __motion_draw_unit_4_bones_dismember_sm41_past},
    {.hash = 0x1B9E7692, .kind = MotionKind::SPRITE, .draw_shader = __motion_draw_imposter_sm3_past},
    {.hash = 0xE42AE09F, .kind = MotionKind::SPRITE, .draw_shader = __motion_draw_imposter_sm41_past},
    {.hash = 0x347F3DD9,
     .motion_shader = __motion_rigid_sm3_past,
     .kind = MotionKind::RIGID,
     .record_shader = __motion_record_rigid_sm3,
     .draw_shader = __motion_draw_rigid_sm3_past},
    {.hash = 0xD830AD9B,
     .motion_shader = __motion_rigid_sm41_past,
     .kind = MotionKind::RIGID,
     .record_shader = __motion_record_rigid_sm41,
     .draw_shader = __motion_draw_rigid_sm41_past},
    {.hash = 0xB06CB969,
     .motion_shader = __motion_rigid_blend_sm3_past,
     .kind = MotionKind::RIGID,
     .record_shader = __motion_record_rigid_blend_sm3,
     .draw_shader = __motion_draw_rigid_blend_sm3_past},
    {.hash = 0x10FE7EBC,
     .motion_shader = __motion_rigid_blend_wind_sm3_past,
     .kind = MotionKind::RIGID,
     .record_shader = __motion_record_rigid_blend_wind_sm3,
     .draw_shader = __motion_draw_rigid_blend_wind_sm3_past},
    // The old ocean finds its water again in last frame's grid in 64-bit Attila alone (motion_sea.hlsli): the 32-bit add-on is frozen.
    {.hash = 0xAB20418F,
     .motion_shader = __motion_ocean_past,
     .kind = (ATTILA64 ? MotionKind::SEA : MotionKind::WIND),
     .draw_shader = (ATTILA64 ? std::span<const uint8_t>(__motion_draw_ocean_sea) : std::span<const uint8_t>(__motion_draw_ocean_past)),
     .places_shader = (ATTILA64 ? std::span<const uint8_t>(__motion_sea_places) : std::span<const uint8_t>())},
    // The Dawnless Days' old ocean, not a twin (TDD_TWINS' note): the game's without the sink over land, its own motion
    // versions.
    {.hash = 0xF80C6EEE,
     .motion_shader = __motion_ocean_tdd_past,
     .kind = (ATTILA64 ? MotionKind::SEA : MotionKind::WIND),
     .draw_shader = (ATTILA64 ? std::span<const uint8_t>(__motion_draw_ocean_tdd_sea) : std::span<const uint8_t>(__motion_draw_ocean_tdd_past)),
     .places_shader = (ATTILA64 ? std::span<const uint8_t>(__motion_sea_places_tdd) : std::span<const uint8_t>())},
    {.hash = 0x772B26FF, .motion_shader = __motion_cloth_sm3_past, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_cloth_sm3, .draw_shader = __motion_draw_cloth_sm3_past},
    {.hash = 0x902253FD, .motion_shader = __motion_cloth_sm41_past, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_cloth_sm41, .draw_shader = __motion_draw_cloth_sm41_past},
    {.hash = 0xD11B5EC7, .motion_shader = __motion_sail_sm3_past, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_sail_sm3, .draw_shader = __motion_draw_sail_sm3_past},
    {.hash = 0x202FA188, .motion_shader = __motion_sail_sm41_past, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_sail_sm41, .draw_shader = __motion_draw_sail_sm41_past},
    {.hash = 0xB2CCA764,
     .motion_shader = __motion_sail_symbol_sm3_past,
     .kind = MotionKind::DEFORMED,
     .record_shader = __motion_capture_sail_symbol_sm3,
     .draw_shader = __motion_draw_sail_symbol_sm3_past},
    {.hash = 0xE9C34FAB,
     .motion_shader = __motion_sail_symbol_sm41_past,
     .kind = MotionKind::DEFORMED,
     .record_shader = __motion_capture_sail_symbol_sm41,
     .draw_shader = __motion_draw_sail_symbol_sm41_past},
    {.hash = 0x8D0D26B9, .motion_shader = __motion_rope_sm3_past, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_rope_sm3, .draw_shader = __motion_draw_rope_sm3_past},
    {.hash = 0x9EECBA5D, .motion_shader = __motion_ocean_deep_past, .kind = MotionKind::HISTORY, .history_textures = 0b10, .draw_shader = __motion_draw_ocean_deep_past},
    {.hash = 0x97101A59, .motion_shader = __motion_ocean_shallow_sm3_past, .kind = MotionKind::HISTORY, .history_textures = 0b1010, .draw_shader = __motion_draw_ocean_shallow_sm3_past},
    {.hash = 0xE0671FA4, .motion_shader = __motion_ocean_shallow_sm4_past, .kind = MotionKind::HISTORY, .history_textures = 0b1010, .draw_shader = __motion_draw_ocean_shallow_sm4_past},
    {.hash = 0xF64EE8CB, .motion_shader = __motion_ocean_coast_past, .kind = MotionKind::HISTORY, .history_textures = 0b101010, .draw_shader = __motion_draw_ocean_coast_past},
}});

// Ray tracing's scene (twattila/rt_scene.hpp): the main view's terrain (rigidterrain geom / custom geom, shader models 3 and
// 4.1, old and new), rigid objects and tree branches, and their capture versions (world positions).
// Rarer Objects in the Rays: the scene's families drawn in no trace (level B: SCENE_SHADERS' held_row). On in the 64-bit
// game: the sun's shadow map stays empty while the rays shadow the sun, so without the row they cast nothing (32-bit too: frozen, left off).
float rays_untraced_casters_row = (ATTILA64 ? 1.f : 0.f);
// The ships' sails and pennants (weightedcloth ps30_gbuffer_noclip, the same bytes in The Dawnless Days): every triangle has its twin turned
// round and the game culls back faces, so a ray meets each sheet twice (RT_THIN_TWICE). A1534802, the same source without faction colours,
// draws the ships' blocks and tackle: solid. The game's MSAA builds draw both and are left out: no rays with MSAA.
constexpr std::array<uint32_t, 1> SAIL_PIXEL_SHADERS = {0x1EC6B741};
// Texture LOD Bias on All Textures (Experimental, graphics_page.hpp; Warhammer III's row): the game's wrapping trilinear
// samplers biased too (texture_lod_bias.hpp SetWrappingTrilinear).
float lod_bias_trilinear_row = 0.f;
// Faster Game CPU Code (graphics_page.hpp, twattila/engine_code.hpp): on by default, every routine proven to give the game's
// results (test/tw_engine_code). The 64-bit port: the engine plugin's game code row at the next start, through
// attila64_plugin_link::MirrorRestartValues.
float engine_code_row = 1.f;
// Picture Before Particles (64-bit only; graphics_page.hpp's Ray Reconstruction rows): anti_aliasing.hpp Settings::color_before_transparency.
float color_before_row = 1.f;
// Shine Detail (RTX Remix) (64-bit only; beside the row above): anti_aliasing.hpp Settings::shine_detail.
float shine_detail_row = 0.f;
// Motion Vector Precision (graphics_page.hpp): anti_aliasing.hpp Settings::motion_format, 0: R32G32_FLOAT (the default),
// 1: R16G16_FLOAT.
float motion_precision_row = 0.f;
// Fast Soldier Vertices (64-bit only; object_motion.hpp SetFetchVertices): NVIDIA's form (Donut's useInputAssembler = false).
float fetch_soldier_vertices_row = 1.f;

// DLSS / XeSS Sharpness on hdr_to_screen's output (anti_aliasing.hpp InstallSharpener).
void SharpenFrame(ID3D11DeviceContext* native, ID3D11Texture2D* frame, float sharpness) {
  // NVIDIA's group size for the card: 128 threads on hers, 256 on any other [NV: NIS_Config.h:137-150 GetOptimalThreadGroupSize].
  twattila::nis_sharpen::Sharpen(native, frame, sharpness, shader_injection,
                                 twattila::dlaa_bridge::OnNvidia()
                                     ? twattila::nis_sharpen::Shaders{.linear = __nis_sharpen, .encoded = __nis_sharpen_sdr}
                                     : twattila::nis_sharpen::Shaders{.linear = __nis_sharpen_256, .encoded = __nis_sharpen_sdr_256});
}
// Faster Render Lists (on by default; graphics_page.hpp): engine_code.hpp's render list push site.
float render_lists_row = 1.f;
// Faster Job Wake-Ups (Experimental, off; graphics_page-style row below): engine_code.hpp's job system sites.
float job_wakeups_row = 0.f;
// Fewer Constant Uploads (on on the 64-bit port; 32-bit: Experimental, off): mods::shader::use_native_d3d11_injection
// (once used, the game's device keeps it: Off after a restart).
float fewer_constant_uploads_row = (ATTILA64 ? 1.f : 0.f);
// Fewer Driver Waits (Experimental, off): buffer_pool.hpp, the game's constant buffers through one ring (Off after a
// restart).
float fewer_driver_waits_row = 0.f;
// Faster Effect Prefetch (Experimental, off): engine_code.hpp's effect tree child sum site and particle update loop site.
float effect_prefetch_row = 0.f;
// Keep Render Core Free (32-bit: Experimental, off, cpu_sets.hpp; the port: the 64-bit engine plugin's render core, its
// core_wanted bit, attila64_plugin_link::Update).
constexpr float KEEP_RENDER_CORE_DEFAULT = ((ATTILA64 && twattila::attila64_plugin_link::RENDER_CORE_DEFAULT) ? 1.f : 0.f);
float keep_render_core_row = KEEP_RENDER_CORE_DEFAULT;
// The port's Keep Render Core Free shows only once its A/B measured it (true since the 11-28 batch, PK2P S-C).
constexpr bool RENDER_CORE_ROW_MEASURED = true;
// Keep Battle Core Free (the port only, on): the 64-bit engine plugin's battle core, its core_wanted bit
// (attila64_plugin_link::Update).
constexpr float KEEP_BATTLE_CORE_DEFAULT = (twattila::attila64_plugin_link::BATTLE_CORE_DEFAULT ? 1.f : 0.f);
float keep_battle_core_row = KEEP_BATTLE_CORE_DEFAULT;
// Effects on All Cores (the port only): 0 Off, 1 Automatic, 2 On, the 64-bit engine plugin's two effect
// core_wanted bits (attila64_plugin_link::Update). Automatic by default (ATN 11-28, after the batch's PK9 starts).
constexpr float EFFECTS_ON_ALL_CORES_DEFAULT = 1.f;
float effects_on_all_cores_row = EFFECTS_ON_ALL_CORES_DEFAULT;
// Faster New Particles and Effects by Kind (the port only): Effects on All Cores' two calls at the next start, through
// the engine plugin (attila64_plugin_link::MirrorSwitch). Their defaults are the plugin's keys'.
constexpr float PARTICLE_ADD_ROW_DEFAULT = (twattila::attila64_plugin::PARTICLE_ADD_DEFAULT != 0 ? 1.f : 0.f);
float particle_add_row = PARTICLE_ADD_ROW_DEFAULT;
constexpr float EFFECT_TYPES_ROW_DEFAULT = (twattila::attila64_plugin::EFFECT_TYPES_DEFAULT != 0 ? 1.f : 0.f);
float effect_types_row = EFFECT_TYPES_ROW_DEFAULT;
// Faster Battle Step (the port only): the 64-bit engine plugin's battle step, its CORE_STEP core_wanted bit
// (attila64_plugin_link::Update). Its default is the plugin's (PK8 11.1: On; S-C passed in the 11-28 batch).
constexpr float FASTER_BATTLE_STEP_DEFAULT = (twattila::attila64_plugin_link::BATTLE_STEP_DEFAULT ? 1.f : 0.f);
float faster_battle_step_row = FASTER_BATTLE_STEP_DEFAULT;
// src: PK8 F1 item 4 (:228-229): CORE_WANTED_DEFAULT holds CORE_STEP for the S-C build, kept at the release only if
// S-C passes and ATN says on (Q1). deviation: from PK8 11.1, which shows the row, because PK2P P1a's form hides it
// until then: the row and its status line show only once S-C measured it (true since the 11-28 batch), and the
// add-on writes the plugin's default until then.
constexpr bool BATTLE_STEP_ROW_MEASURED = true;
// Multithreaded Collisions (the port only): the 64-bit engine plugin's contact split, its CORE_SPLIT
// core_wanted bit (attila64_plugin_link::Update). Its default is the plugin's: On (ATN 12-06 after the batch's G-E1,
// +7 % battle steps for about 2 % fps; PK8 Stage B 14 had Off).
constexpr float MULTITHREADED_COLLISIONS_DEFAULT = (twattila::attila64_plugin_link::CONTACT_SPLIT_DEFAULT ? 1.f : 0.f);
float multithreaded_collisions_row = MULTITHREADED_COLLISIONS_DEFAULT;
// deviation: from PK8 Stage B 14, which gives no state before the batch, because PK2P P1a's form hides the row (as
// BATTLE_STEP_ROW_MEASURED does): the row and its status line show only once the batch measured it (true since the
// 12-06 batch's G-E1), and while hidden the add-on writes no CORE_SPLIT (rp1a_ S1).
constexpr bool CONTACT_SPLIT_ROW_MEASURED = true;
// Battle Hand-over (the port only, Experimental): the 64-bit engine plugin's hand-over point, its CORE_HAND_OVER_POINT
// core_wanted bit (attila64_plugin_link::Update). Its default is the plugin's: On (ATN 12-15 after the 12-14 batch,
// +3 % battle steps, frame times unchanged).
constexpr float BATTLE_HAND_OVER_DEFAULT = (twattila::attila64_plugin_link::HAND_OVER_DEFAULT ? 1.f : 0.f);
float battle_hand_over_row = BATTLE_HAND_OVER_DEFAULT;
// Loader Frame Cap (the port only, off: ATN 11-26): the 64-bit loader's 240 fps cap at the next start, through the
// engine plugin (attila64_plugin_link::MirrorRestartValues).
float loader_frame_cap_row = 0.f;
// Skip Sprite Shadow Builds (the port only, Experimental, off): the sprite shadows row's builder guard at the next
// start, through the engine plugin (attila64_plugin_link::MirrorSwitch). Off as the plugin's key: off until a game run
// shows no stale sprite drawn (attila64_plugin main.cpp).
float sprite_shadow_build_row = 0.f;
// Parallel Node Clears and List Warm (the port only, on: ATN 12-07): the node clears and list warm rows at the next
// start, through the engine plugin (attila64_plugin_link::MirrorSwitch). On as the plugin's keys.
float parallel_node_clears_row = 1.f;
float list_warm_row = 1.f;
// Soldier Runs (the port only): the soldier runs row at the next start, through the engine plugin
// (attila64_plugin_link::MirrorSwitch). Its default is the plugin's key's (on: the same draws, less main-thread time).
constexpr float SOLDIER_RUNS_ROW_DEFAULT = (twattila::attila64_plugin::SOLDIER_RUNS_DEFAULT != 0 ? 1.f : 0.f);
float soldier_runs_row = SOLDIER_RUNS_ROW_DEFAULT;
// Soldier Pack on Several Cores (the port only): the plugin's PackRows at the next start (MirrorSwitch). Its default is
// the plugin's key's.
constexpr float SOLDIER_PACK_DEFAULT = (twattila::attila64_plugin::PACK_ROWS_DEFAULT != 0 ? 1.f : 0.f);
float soldier_pack_row = SOLDIER_PACK_DEFAULT;
// Pack Only Drawn Soldiers and Skip Mouse Picking Lists (the port only): the plugin's PackDrawnOnly and PickingLists at the
// next start (MirrorSwitch). Their defaults are the plugin's keys' (on: the same picture, less main-thread time).
constexpr float PACK_DRAWN_ONLY_ROW_DEFAULT = (twattila::attila64_plugin::PACK_DRAWN_ONLY_DEFAULT != 0 ? 1.f : 0.f);
float pack_drawn_only_row = PACK_DRAWN_ONLY_ROW_DEFAULT;
constexpr float PICKING_LISTS_ROW_DEFAULT = (twattila::attila64_plugin::PICKING_LISTS_DEFAULT != 0 ? 1.f : 0.f);
float picking_lists_row = PICKING_LISTS_ROW_DEFAULT;
// Sound Guard (the port only, on: a fix): the sound guard row's relay at the next start, through the engine plugin
// (attila64_plugin_link::MirrorSwitch). On as the plugin's key.
float sound_guard_row = 1.f;
// Early Soldier Sort (the port only): the plugin's EarlySoldierSort at the next start (MirrorSwitch). Its default is the
// plugin's key's.
constexpr float EARLY_SOLDIER_SORT_ROW_DEFAULT = (twattila::attila64_plugin::EARLY_SOLDIER_SORT_DEFAULT != 0 ? 1.f : 0.f);
float early_soldier_sort_row = EARLY_SOLDIER_SORT_ROW_DEFAULT;
// Collision Prefetch (the port only): the contact split row's prefetches at the next start, through the engine plugin
// (attila64_plugin_link::MirrorSwitch). Its default is the plugin's key's (on, R-1548).
constexpr float COLLISION_PREFETCH_DEFAULT = (twattila::attila64_plugin::CONTACT_PREFETCH_DEFAULT != 0 ? 1.f : 0.f);
float contact_prefetch_row = COLLISION_PREFETCH_DEFAULT;
// AVX2 Game Code, Faster Line Of Sight, Faster Fatigue Lookups, the Faster Soldier, Scenery, Vegetation and Detail
// Pools, Faster Scenery List Sort, Faster Square Roots, Fewer Draw List Writes and Faster Billboard Count (the port
// only): the game code row's own pieces at the next start, through the engine plugin
// (attila64_plugin_link::MirrorSwitch). Their defaults are the plugin's keys' (today all on but Faster Line Of Sight,
// off until its bars pass).
constexpr float AVX2_GAME_CODE_DEFAULT = (twattila::attila64_plugin::GAME_CODE_AVX2_DEFAULT != 0 ? 1.f : 0.f);
constexpr float SOLDIERS_AHEAD_DEFAULT = (twattila::attila64_plugin::SOLDIERS_AHEAD_DEFAULT != 0 ? 1.f : 0.f);
float soldiers_ahead_row = SOLDIERS_AHEAD_DEFAULT;
constexpr float PART_COPY_DEFAULT = (twattila::attila64_plugin::PART_COPY_DEFAULT != 0 ? 1.f : 0.f);
float part_copy_row = PART_COPY_DEFAULT;
constexpr float FASTER_SOLDIER_BONES_DEFAULT = (twattila::attila64_plugin::POSE_MULTIPLY_DEFAULT != 0 ? 1.f : 0.f);
float soldier_bones_row = FASTER_SOLDIER_BONES_DEFAULT;
constexpr float FASTER_LINE_OF_SIGHT_DEFAULT = (twattila::attila64_plugin::LOS_LANES_DEFAULT != 0 ? 1.f : 0.f);
constexpr float FASTER_FATIGUE_LOOKUPS_DEFAULT = (twattila::attila64_plugin::FATIGUE_MEMO_DEFAULT != 0 ? 1.f : 0.f);
constexpr float FASTER_SOLDIER_POOL_DEFAULT = (twattila::attila64_plugin::SOLDIER_POOL_DEFAULT != 0 ? 1.f : 0.f);
constexpr float FASTER_SCENERY_POOL_DEFAULT = (twattila::attila64_plugin::SCENERY_POOL_DEFAULT != 0 ? 1.f : 0.f);
constexpr float FASTER_VEGETATION_POOL_DEFAULT = (twattila::attila64_plugin::VEGETATION_POOL_DEFAULT != 0 ? 1.f : 0.f);
constexpr float FASTER_DETAIL_POOL_DEFAULT = (twattila::attila64_plugin::DETAIL_POOL_DEFAULT != 0 ? 1.f : 0.f);
constexpr float FASTER_SCENERY_LIST_SORT_DEFAULT =
    (twattila::attila64_plugin::OBJECT_LIST_SORT_DEFAULT != 0 ? 1.f : 0.f);
constexpr float FASTER_SQUARE_ROOTS_DEFAULT = (twattila::attila64_plugin::SQRT_IN_PLACE_DEFAULT != 0 ? 1.f : 0.f);
constexpr float FEWER_DRAW_LIST_WRITES_DEFAULT = (twattila::attila64_plugin::HAS_ITEMS_DEFAULT != 0 ? 1.f : 0.f);
constexpr float FASTER_BILLBOARD_COUNT_DEFAULT = (twattila::attila64_plugin::FLAG_AHEAD_DEFAULT != 0 ? 1.f : 0.f);
float game_code_avx2_row = AVX2_GAME_CODE_DEFAULT;
float los_lanes_row = FASTER_LINE_OF_SIGHT_DEFAULT;
// AVX-512 Game Code and Faster Engine Fix Conversions (the port only), at the next start
// (attila64_plugin_link::MirrorSwitch): the second is the plugin's forms over the float-to-integer blocks the Engine
// Performance Fix 7.7.1 placed, the first their AVX-512 rounding form and the sprite rows' AVX-512 stub, which needs
// no Engine Performance Fix. On as the plugin's keys.
float game_code_avx512_row = (twattila::attila64_plugin::GAME_CODE_AVX512_DEFAULT != 0 ? 1.f : 0.f);
float perffix_blocks_row = (twattila::attila64_plugin::PERFFIX_BLOCKS_DEFAULT != 0 ? 1.f : 0.f);
float fatigue_memo_row = FASTER_FATIGUE_LOOKUPS_DEFAULT;
float soldier_pool_row = FASTER_SOLDIER_POOL_DEFAULT;
float scenery_pool_row = FASTER_SCENERY_POOL_DEFAULT;
float vegetation_pool_row = FASTER_VEGETATION_POOL_DEFAULT;
float detail_pool_row = FASTER_DETAIL_POOL_DEFAULT;
float object_list_sort_row = FASTER_SCENERY_LIST_SORT_DEFAULT;
float sqrt_in_place_row = FASTER_SQUARE_ROOTS_DEFAULT;
float has_items_row = FEWER_DRAW_LIST_WRITES_DEFAULT;
float flag_ahead_row = FASTER_BILLBOARD_COUNT_DEFAULT;
// Faster Unit Data Copy (the port only): the unit copy row at the next start, through the engine plugin
// (attila64_plugin_link::MirrorSwitch). Off as the plugin's key, until its in-game bar passes.
float unit_copy_row = 0.f;
// Faster Formation Sorting (the port only): the formation sort row at the next start, through the engine plugin
// (attila64_plugin_link::MirrorSwitch). On as the plugin's key: the same places, bit for bit.
constexpr float FORMATION_SORT_ROW_DEFAULT = (twattila::attila64_plugin::FORMATION_SORT_DEFAULT != 0 ? 1.f : 0.f);
float formation_sort_row = FORMATION_SORT_ROW_DEFAULT;
// Battle Step First (the port only): the step pieces row at the next start (MirrorSwitch). Its default is the plugin's
// key's.
constexpr float STEP_PIECES_ROW_DEFAULT = (twattila::attila64_plugin::STEP_PIECES_FIRST_DEFAULT != 0 ? 1.f : 0.f);
float step_pieces_row = STEP_PIECES_ROW_DEFAULT;
// The restart notes' text: UI 4K Mod Compatibility's, and the port's audio and Loader Frame Cap notes.
constexpr const char* RESTART_NOW = "Restart the game now to apply this!";
// Parallel Effect Update (Experimental, off): effect_update.hpp, the game's effect update on the worker pool. Parallel Effect Spawns
// (off, needs the row above): its particle spawns on the pool too. Cached Particle Count (32-bit: off): engine_code.hpp's visible particle sum
// once per update of a node instead of once per view; on the port the engine plugin's particle sum row at the next start
// (attila64_plugin_link::MirrorSwitch), its default the plugin's key's.
float effect_update_row = 0.f;
float effect_spawns_row = 0.f;
constexpr float PARTICLE_COUNT_ROW_DEFAULT =
    ((ATTILA64 && twattila::attila64_plugin::CACHED_PARTICLE_COUNT_DEFAULT != 0) ? 1.f : 0.f);
float particle_count_row = PARTICLE_COUNT_ROW_DEFAULT;
// Worker Threads (Experimental): the threads, the render thread included, that worker_pool.hpp's users may use.
float worker_threads_row = 4.f;
// Animation Rows on Workers (Experimental, on): animation_rows.hpp, the game's animation texture fill on the worker pool. A
// bench's RENODX_TW_ANIMATION_CHECK, read with the env generation, makes On a Check (never a player's).
float animation_rows_row = 1.f;
bool animation_check_env = false;
// The env generation: the pool reads RENODX_TW_WORKER_LIMITS and RENODX_TW_POOL_SPIN_US again when it changes (test_hooks'
// "env." set keys bump it after they set a variable).
std::atomic<uint32_t> worker_env_generation = 0;
// A bench's RENODX_TW_WORKER_TRACE, read once at the start: engine_code puts the pending list sweep's trace site in only then, never for a player.
const bool worker_trace_env = (GetEnvironmentVariableA("RENODX_TW_WORKER_TRACE", nullptr, 0) != 0);
// Exit Job Drain (engine_code.hpp 21., a bug fix: no row): a bench's RENODX_TW_EXIT_DRAIN=0, read once at the start, takes it out (the end batch's
// "part Off" run); never a player's.
const bool exit_job_drain_on = [] {
  std::array<char, 2> value = {};
  return !(GetEnvironmentVariableA("RENODX_TW_EXIT_DRAIN", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '0');
}();
// The CPUs the game may use (cpu_sets.hpp), the worker pool's budget (worker_pool.hpp's BudgetWorkers; a bug fix: no row): a
// bench's RENODX_TW_GAME_CPUS=N, read once at the start, sets them (0: not known, no limit: knob studies above K8, the pool as
// before); never a player's. A value that does not parse is said at the attach and ignored.
const std::optional<uint32_t> game_cpus_env = []() -> std::optional<uint32_t> {
  std::array<char, 16> value = {};
  const DWORD length = GetEnvironmentVariableA("RENODX_TW_GAME_CPUS", value.data(), static_cast<DWORD>(value.size()));
  if (length == 0 || length >= value.size()) return std::nullopt;
  uint32_t cpus = 0;
  if (const auto [end, error] = std::from_chars(value.data(), value.data() + length, cpus); error != std::errc() || end != value.data() + length) {
    return std::nullopt;
  }
  return cpus;
}();
// A bench's RENODX_TW_COUNT_CHECK (set at all), read again when the env generation changes: Cached Particle Count also runs the game's
// sum on every call and compares it with its cache; never a player's.
bool particle_count_check_env = false;
uint32_t worker_env_read_generation = ~0u;
// Where the game's own threads start (the job workers in the engine's DLL); the rest is the driver's, audio's, etc.
constexpr std::array<const wchar_t*, 2> GAME_THREAD_MODULES = {nullptr, L"empire.retail.dll"};
// Faster Emitter Prefetch (Experimental, off): engine_code.hpp's emitter update loop site, a row of its own so that a bench
// can decide it apart from Faster Effect Prefetch.
float emitter_prefetch_row = 0.f;
// Faster Particle Prefetch (Experimental, off): engine_code.hpp's particle writer table entry site, a row of its own.
float particle_prefetch_row = 0.f;
// Faster Sweep Prefetch (Experimental, off): engine_code.hpp's pending list sweep site, a row of its own.
float sweep_prefetch_row = 0.f;
#if defined(TWATTILA_DRAW_RECORDING)
// Threaded Draw Recording (Experimental, Workers; draw_recording.hpp): the stage, the four loop groups (bit g of
// draw_recording::Settings::loops, in the order of draw_recording::Group; all on) and the B dispatchers' families. The groups and
// the families are hidden (ReShade.ini only), as are the two fill rows below (parked: slower in the end batch).
float draw_recording_stage_row = 6.f;
std::array<float, 4> draw_recording_group_rows = {1.f, 1.f, 1.f, 1.f};
float draw_recording_families_row = 255.f;
// Parallel Instance Fill (off, hidden): instance_fill.hpp, the ring buffer fills of the draw passes on the worker pool.
float instance_fill_row = 0.f;
// Fill With Draw Recording (off, hidden): the fill's job stays open to the draw dispatcher's cut (instance_fill.hpp's stubs,
// draw_recording.hpp's fold).
float fill_fold_row = 0.f;

// One of the four group rows: its key and label, the tooltip's loop.
renodx::utils::settings::Setting* DrawRecordingGroupRow(const char* key, const char* label, size_t group, const char* tooltip) {
  return new renodx::utils::settings::Setting{
      .key = key,
      .binding = &draw_recording_group_rows[group],
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 1.f,
      .label = label,
      .section = "Graphics (Experimental)",
      .tooltip = tooltip,
      .labels = {"Off", "On"},
      .is_visible = [] { return false; },
  };
}
#endif

#ifdef TWATTILA_HIT_MATERIALS
// The scene shaders' versions that bring a hit's values too (rt_material_table.hpp): of what is placed, and of the cloth, sails and ropes that are
// captured as drawn. A tree's still copy and its rows are of one kind, along the ground or upright: one of each would lean.
constexpr auto HIT_VALUES = std::to_array<twattila::rt_material::ValuesShaders>({
    {.hash = 0x347F3DD9, .layout = twattila::rt_material::Layout::RIGID, .capture = __rt_capture_rigid_sm3_values, .cut_out = __rt_capture_rigid_cut_out_sm3_values, .rows = __rt_rows_rigid_values},
    {.hash = 0xD830AD9B, .layout = twattila::rt_material::Layout::RIGID, .capture = __rt_capture_rigid_sm41_values, .cut_out = __rt_capture_rigid_cut_out_sm41_values, .rows = __rt_rows_rigid_values},
    {.hash = 0x9AEE504E, .layout = twattila::rt_material::Layout::RIGID, .capture = __rt_capture_rigid_sm41_values, .rows = __rt_rows_rigid_values},
    {.hash = 0xE03E161C, .layout = twattila::rt_material::Layout::RIGID, .capture = __rt_capture_rigid_terrain_blend_sm3_values, .rows = __rt_rows_rigid_values, .is_depth_draw = true},
    {.hash = 0xB06CB969, .layout = twattila::rt_material::Layout::BLEND, .capture = __rt_capture_rigid_blend_sm3_values, .rows = __rt_rows_rigid_blend_values},
    {.hash = 0x10FE7EBC, .layout = twattila::rt_material::Layout::BLEND, .capture = __rt_capture_rigid_blend_wind_sm3_values, .rows = __rt_rows_rigid_blend_values},
    {.hash = 0x77B993FD, .layout = twattila::rt_material::Layout::BRANCH, .rest = {__rt_capture_branch_rest_ground_values, __rt_capture_branch_rest_upright_values}, .rows = __rt_rows_tree_values, .upright_rows = __rt_rows_tree_upright_values},
    {.hash = 0xB8C3E83D, .layout = twattila::rt_material::Layout::BRANCH, .rest = {__rt_capture_branch_rest_ground_values, __rt_capture_branch_rest_upright_values}, .rows = __rt_rows_tree_values, .upright_rows = __rt_rows_tree_upright_values},
    {.hash = 0x6EEF4062, .layout = twattila::rt_material::Layout::BRANCH, .rest = {__rt_capture_branch_rest_ground_values, __rt_capture_branch_rest_upright_values}, .rows = __rt_rows_tree_values, .upright_rows = __rt_rows_tree_upright_values},
    {.hash = 0x46C616F0, .layout = twattila::rt_material::Layout::LEAF, .rest = {__rt_capture_leaf_rest_ground_values, __rt_capture_leaf_rest_upright_values}, .rows = __rt_rows_tree_values, .upright_rows = __rt_rows_tree_upright_values},
    {.hash = 0x5B880546, .layout = twattila::rt_material::Layout::LEAF, .rest = {__rt_capture_leaf_rest_ground_values, __rt_capture_leaf_rest_upright_values}, .rows = __rt_rows_tree_values, .upright_rows = __rt_rows_tree_upright_values},
    {.hash = 0xCABCB9D1, .layout = twattila::rt_material::Layout::LEAF, .rest = {__rt_capture_leaf_rest_ground_values, __rt_capture_leaf_rest_upright_values}, .rows = __rt_rows_tree_values, .upright_rows = __rt_rows_tree_upright_values, .drawn = __rt_capture_leaf_sm5_values},
    {.hash = 0xF3741248, .layout = twattila::rt_material::Layout::GRASS, .capture = __rt_capture_grass_sm5_values, .rows = __rt_rows_grass_values, .drawn = __rt_capture_grass_sm5_values},
    {.hash = 0x01FA9CDE, .layout = twattila::rt_material::Layout::GRASS, .capture = __rt_capture_grass_sm4_values, .rows = __rt_rows_grass_values},
    {.hash = 0x4D50E1C7, .layout = twattila::rt_material::Layout::BILLBOARD, .rows = __rt_rows_far_tree_values},
    {.hash = 0x398BD3DF, .layout = twattila::rt_material::Layout::BILLBOARD, .rows = __rt_rows_far_tree_values},
    {.hash = 0xB2585ABA, .layout = twattila::rt_material::Layout::BILLBOARD, .rows = __rt_rows_far_tree_values},
    {.hash = 0x924D7813, .layout = twattila::rt_material::Layout::CAMPAIGN_VEGETATION, .capture = __rt_capture_campaign_vegetation_values},
    {.hash = 0x819A414C, .layout = twattila::rt_material::Layout::CAMPAIGN_VEGETATION, .capture = __rt_capture_campaign_vegetation_values},
    {.hash = 0x4657DA8A, .layout = twattila::rt_material::Layout::CAMPAIGN_TREE, .capture = __rt_capture_campaign_tree_values, .rows = __rt_rows_campaign_tree_values},
    {.hash = 0x772B26FF, .layout = twattila::rt_material::Layout::CLOTH, .capture = __rt_capture_cloth_sm3_values},
    {.hash = 0x902253FD, .layout = twattila::rt_material::Layout::CLOTH, .capture = __rt_capture_cloth_sm41_values},
    {.hash = 0xD11B5EC7, .layout = twattila::rt_material::Layout::SAIL, .capture = __rt_capture_sail_sm3_values},
    {.hash = 0x202FA188, .layout = twattila::rt_material::Layout::SAIL, .capture = __rt_capture_sail_sm41_values},
    {.hash = 0x8D0D26B9, .layout = twattila::rt_material::Layout::ROPE, .capture = __rt_capture_rope_sm3_values},
    {.hash = 0x3926A823, .layout = twattila::rt_material::Layout::ROPE, .capture = __rt_capture_rope_rigid_sm3_values, .rows = __rt_rows_rope_rigid_values},
});
#endif

static_assert(std::ranges::equal(twattila::blended_foliage::HASHES,
                                 twattila::forward_census::FORWARD_ROWS | std::views::filter([](const auto& row) {
                                   return row.family == twattila::forward_census::ForwardFamily::OIT_FOLIAGE;
                                 }),
                                 {}, {}, &twattila::forward_census::ForwardRow::hash));

constexpr auto SCENE_SHADERS = WithTwins<19, &twattila::rt_scene::SceneShader::hash>(
    std::array<twattila::rt_scene::SceneShader, 44>{{
    {.hash = 0x51FCE4CC, .capture_shader = __rt_capture_terrain_sm3, .terrain = true, .follows_camera = true},
    {.hash = 0x2FF76986, .capture_shader = __rt_capture_terrain_sm41, .terrain = true, .follows_camera = true},
    {.hash = 0x6ECB6C09, .capture_shader = __rt_capture_terrain_old_sm41, .terrain = true, .follows_camera = true},
    {.hash = 0x28399869, .capture_shader = __rt_capture_terrain_old_sm3, .terrain = true, .follows_camera = true},
    {.hash = 0x6A0D0455, .capture_shader = __rt_capture_terrain_custom_material_sm3, .terrain = true, .drawn_in_passes = true, .follows_camera = true},
    {.hash = 0xD8DA0B13, .capture_shader = __rt_capture_terrain_custom_material_sm41, .terrain = true, .drawn_in_passes = true, .follows_camera = true},
    {.hash = 0x829CDC4F, .capture_shader = __rt_capture_terrain_custom_sm41, .terrain = true, .drawn_in_passes = true, .follows_camera = true},
    {.hash = 0xF1C6020E, .capture_shader = __rt_capture_terrain_custom_sm3, .terrain = true, .drawn_in_passes = true, .follows_camera = true},
    {.hash = 0x347F3DD9, .capture_shader = __rt_capture_rigid_sm3, .rows_shader = __motion_record_rigid_sm3, .cut_out_shader = __rt_capture_rigid_cut_out_sm3, .thin_when_written = true, .cloth_by_picture = true},
    {.hash = 0xD830AD9B, .capture_shader = __rt_capture_rigid_sm41, .rows_shader = __motion_record_rigid_sm41, .cut_out_shader = __rt_capture_rigid_cut_out_sm41, .thin_when_written = true, .cloth_by_picture = true},
    {.hash = 0xB06CB969, .capture_shader = __rt_capture_rigid_blend_sm3, .rows_shader = __motion_record_rigid_blend_sm3},
    {.hash = 0x10FE7EBC, .capture_shader = __rt_capture_rigid_blend_wind_sm3, .rows_shader = __motion_record_rigid_blend_wind_sm3},
    // Rigid objects with the game's Tessellation on (rigidcommon vs30_displacement, HS 0A3E0133, DS 1C0B3B3A; in no trace): D830AD9B's
    // placement and world position (the same instructions), the patches without the domain shader's displacement, which fades out
    // 5 to 20 m from the camera (test/tw_attila_builds).
    {.hash = 0x9AEE504E, .capture_shader = __rt_capture_rigid_sm41, .rows_shader = __motion_record_rigid_sm41, .patch_triangles = true, .held_row = &rays_untraced_casters_row},
    // Rocks and cliffs blended into the terrain (rigidterrainblend): its depth pass (its material pass has no camera).
    {.hash = 0xE03E161C, .capture_shader = __rt_capture_rigid_terrain_blend_sm3, .rows_shader = __motion_record_rigid_terrain_blend_sm3},
    // Trees: a still copy stands by the rows its vertices follow, in its rest pose (SceneShader::upright_rows_shader; test/tw_plant_rays).
    {.hash = 0x77B993FD, .capture_shader = __rt_capture_branch_sm3, .rows_shader = __motion_record_tree, .upright_rows_shader = __rt_rows_tree_upright,
     .rest_shaders = {__rt_capture_branch_rest_ground, __rt_capture_branch_rest_upright}, .plant_facts_shader = __rt_plant_facts_branch, .sways = true},
    {.hash = 0xB8C3E83D, .capture_shader = __rt_capture_branch_sm41, .rows_shader = __motion_record_tree, .upright_rows_shader = __rt_rows_tree_upright,
     .rest_shaders = {__rt_capture_branch_rest_ground, __rt_capture_branch_rest_upright}, .plant_facts_shader = __rt_plant_facts_branch, .sways = true},
    {.hash = 0x6EEF4062, .capture_shader = __rt_capture_branch_sm5, .rows_shader = __motion_record_tree, .upright_rows_shader = __rt_rows_tree_upright,
     .rest_shaders = {__rt_capture_branch_rest_ground, __rt_capture_branch_rest_upright}, .plant_facts_shader = __rt_plant_facts_branch, .sways = true},
    // Leaves: with Alpha Blend on the near ones have another vertex shader and are blended (blended_foliage.hpp), one mesh all the same.
    {.hash = 0x46C616F0, .capture_shader = __rt_capture_leaf_sm3, .rows_shader = __motion_record_tree, .upright_rows_shader = __rt_rows_tree_upright,
     .rest_shaders = {__rt_capture_leaf_rest_ground, __rt_capture_leaf_rest_upright}, .plant_facts_shader = __rt_plant_facts_leaf, .foliage = true,
     .key_family = 0x46C616F0, .blended_pixel_shaders = twattila::blended_foliage::HASHES},
    {.hash = 0x5B880546, .capture_shader = __rt_capture_leaf_sm41, .rows_shader = __motion_record_tree, .upright_rows_shader = __rt_rows_tree_upright,
     .rest_shaders = {__rt_capture_leaf_rest_ground, __rt_capture_leaf_rest_upright}, .plant_facts_shader = __rt_plant_facts_leaf, .foliage = true,
     .key_family = 0x46C616F0, .blended_pixel_shaders = twattila::blended_foliage::HASHES},
    {.hash = 0xCABCB9D1, .capture_shader = __rt_capture_leaf_sm5, .rows_shader = __motion_record_tree, .upright_rows_shader = __rt_rows_tree_upright,
     .rest_shaders = {__rt_capture_leaf_rest_ground, __rt_capture_leaf_rest_upright}, .plant_facts_shader = __rt_plant_facts_leaf, .foliage = true,
     .key_family = 0x46C616F0, .blended_pixel_shaders = twattila::blended_foliage::HASHES},
    // Batched Unit Capture (on by default): the units' compact draws (weightedcommon vs30_main: 2 bones a vertex; main_4_bones: 4;
    // each with or without dismemberment) streamed as their mesh and rows, their corners their capture version's own code in one
    // pass (test/tw_rays_captures B).
    {.hash = 0x5F9CD405, .capture_shader = __rt_capture_unit_sm3, .cut_out_shader = __rt_capture_unit_cut_out_sm3, .dynamic = true,
     .batch_mesh_shader = __rt_batch_unit_mesh, .batch_rows_shader = __rt_batch_unit_rows, .batch_compute = __rt_batch_unit_sm3},
    {.hash = 0x0ECFE74C, .capture_shader = __rt_capture_unit_4_bones_sm3, .cut_out_shader = __rt_capture_unit_4_bones_cut_out_sm3, .dynamic = true,
     .thin_pixel_shaders = SAIL_PIXEL_SHADERS,
     .batch_mesh_shader = __rt_batch_unit_4_bones_mesh, .batch_mesh_texels = 3, .batch_rows_shader = __rt_batch_unit_4_bones_rows,
     .batch_compute = __rt_batch_unit_4_bones_sm3},
    {.hash = 0xDAC80ECC, .capture_shader = __rt_capture_unit_dismember_sm3, .cut_out_shader = __rt_capture_unit_dismember_cut_out_sm3, .dynamic = true, .severed = true,
     .batch_mesh_shader = __rt_batch_unit_mesh, .batch_rows_shader = __rt_batch_unit_rows, .batch_compute = __rt_batch_unit_dismember_sm3},
    {.hash = 0xC2AA8FDA, .capture_shader = __rt_capture_unit_4_bones_dismember_sm3, .cut_out_shader = __rt_capture_unit_4_bones_dismember_cut_out_sm3, .dynamic = true, .severed = true,
     .batch_mesh_shader = __rt_batch_unit_4_bones_mesh, .batch_mesh_texels = 3, .batch_rows_shader = __rt_batch_unit_4_bones_rows,
     .batch_compute = __rt_batch_unit_4_bones_dismember_sm3},
    {.hash = 0xA691CFF4, .capture_shader = __rt_capture_unit_sm41, .cut_out_shader = __rt_capture_unit_cut_out_sm41, .dynamic = true,
     .batch_mesh_shader = __rt_batch_unit_mesh, .batch_rows_shader = __rt_batch_unit_rows, .batch_compute = __rt_batch_unit_sm41},
    {.hash = 0x372628AB, .capture_shader = __rt_capture_unit_4_bones_sm41, .cut_out_shader = __rt_capture_unit_4_bones_cut_out_sm41, .dynamic = true,
     .batch_mesh_shader = __rt_batch_unit_4_bones_mesh, .batch_mesh_texels = 3, .batch_rows_shader = __rt_batch_unit_4_bones_rows,
     .batch_compute = __rt_batch_unit_4_bones_sm41},
    {.hash = 0xEA1AEB0E, .capture_shader = __rt_capture_unit_dismember_sm41, .cut_out_shader = __rt_capture_unit_dismember_cut_out_sm41, .dynamic = true, .severed = true,
     .batch_mesh_shader = __rt_batch_unit_mesh, .batch_rows_shader = __rt_batch_unit_rows, .batch_compute = __rt_batch_unit_dismember_sm41},
    {.hash = 0x31B66A15, .capture_shader = __rt_capture_unit_4_bones_dismember_sm41, .cut_out_shader = __rt_capture_unit_4_bones_dismember_cut_out_sm41, .dynamic = true, .severed = true,
     .batch_mesh_shader = __rt_batch_unit_4_bones_mesh, .batch_mesh_texels = 3, .batch_rows_shader = __rt_batch_unit_4_bones_rows,
     .batch_compute = __rt_batch_unit_4_bones_dismember_sm41},
    // Grass placed (its instance rows), swaying within its share, past it still (rt_rows_grass); near and far one mesh, as the leaves.
    {.hash = 0xF3741248, .capture_shader = __rt_capture_grass_sm5, .rows_shader = __rt_rows_grass, .foliage = true, .grass = true, .key_family = 0x01FA9CDE,
     .blended_pixel_shaders = twattila::blended_foliage::HASHES},
    {.hash = 0x01FA9CDE, .capture_shader = __rt_capture_grass_sm4, .rows_shader = __rt_rows_grass, .foliage = true, .grass = true, .key_family = 0x01FA9CDE,
     .blended_pixel_shaders = twattila::blended_foliage::HASHES},
    // Cloth (banners, tents) and sails: thin, captured every frame (the CPU moves them).
    {.hash = 0x772B26FF, .capture_shader = __rt_capture_cloth_sm3, .dynamic = true, .thin = true},
    {.hash = 0x902253FD, .capture_shader = __rt_capture_cloth_sm41, .dynamic = true, .thin = true},
    {.hash = 0xD11B5EC7, .capture_shader = __rt_capture_sail_sm3, .dynamic = true, .thin = true},
    {.hash = 0x202FA188, .capture_shader = __rt_capture_sail_sm41, .dynamic = true, .thin = true},
    // Ropes: ribbons the game turns to the camera, solid, captured every frame as drawn (Rome II's 4F90C2B5); the CPU's (8D0D26B9, in no
    // trace) and the placed ones (3926A823, turned in view space: back to the world through inv_view; the ships' rigging, a triangle
    // strip, drawn in sea battles: DEBUG44's sea1, so not held).
    {.hash = 0x8D0D26B9, .capture_shader = __rt_capture_rope_sm3, .dynamic = true, .rope = true, .held_row = &rays_untraced_casters_row},
    {.hash = 0x3926A823, .capture_shader = __rt_capture_rope_rigid_sm3, .dynamic = true, .rope = true},
    // Sprite soldiers: cards facing the sun, cut out by their diffuse map's alpha.
    // Each with its Shader Model 4.1 / 5 builds (E42AE09F; 398BD3DF, B2585ABA): the same instructions, only the version
    // token and dcl_globalFlags differ (tools/tw/attila_gaps/atg_cards_bytes.txt; no trace drew them: level B).
    {.hash = 0x1B9E7692, .capture_shader = __rt_capture_imposter, .dynamic = true, .foliage = true, .sun_facing = true, .standing_cards = true, .mask_limit = &twattila::rt_scene::SPRITE_SOLDIER_LIMIT},
    {.hash = 0xE42AE09F, .capture_shader = __rt_capture_imposter, .dynamic = true, .foliage = true, .sun_facing = true, .standing_cards = true, .mask_limit = &twattila::rt_scene::SPRITE_SOLDIER_LIMIT},
    // Far trees' billboards: the same, each showing the tree from the sun; a tree with baked cards placed (Far Trees in Ray Tracing at Every Ray).
    {.hash = 0x4D50E1C7, .capture_shader = __rt_capture_billboard, .card_rows_shader = __rt_rows_far_tree, .dynamic = true, .foliage = true, .sun_facing = true, .far_tree = true, .mask_slot = 1},
    {.hash = 0x398BD3DF, .capture_shader = __rt_capture_billboard, .card_rows_shader = __rt_rows_far_tree, .dynamic = true, .foliage = true, .sun_facing = true, .far_tree = true, .mask_slot = 1},
    {.hash = 0xB2585ABA, .capture_shader = __rt_capture_billboard, .card_rows_shader = __rt_rows_far_tree, .dynamic = true, .foliage = true, .sun_facing = true, .far_tree = true, .mask_slot = 1},
    // The campaign's plants and forests, and its trees: placed like the battle's, no wind.
    {.hash = 0x924D7813, .capture_shader = __rt_capture_campaign_vegetation, .rows_shader = __rt_rows_campaign_vegetation, .foliage = true, .still = true},
    {.hash = 0x819A414C, .capture_shader = __rt_capture_campaign_vegetation, .rows_shader = __rt_rows_campaign_vegetation, .foliage = true, .still = true},
    {.hash = 0x4657DA8A, .capture_shader = __rt_capture_campaign_tree, .rows_shader = __rt_rows_campaign_tree, .foliage = true, .still = true},
}});

#if defined(RENODX_TW_TRACED_GI_FORM)
// What each draw is, for NRD and the screen-space Light Bounce (material_id.hpp InstallMarks). Not the ropes: thousands of draws at sea.
// Grass, leaves, far trees and the campaign's plants are lit alike from both sides: leaves and campaign plants are drawn without
// culling and no pixel shader asks for the side, a blade of grass has the ground's normal on both. Branches and cloth are culled: each
// side has its own.
constexpr auto MARKED_SHADERS = WithTwins<11, &twattila::material_id::MarkedShader::hash>(
    std::array<twattila::material_id::MarkedShader, 40>{{
    // Grass (shader models 5 and 4), leaves, branches.
    {.hash = 0xF3741248, .mark = twattila::material_id::MARK_STRAND},
    {.hash = 0x01FA9CDE, .mark = twattila::material_id::MARK_STRAND},
    {.hash = 0x46C616F0, .mark = twattila::material_id::MARK_STRAND},
    {.hash = 0x5B880546, .mark = twattila::material_id::MARK_STRAND},
    {.hash = 0xCABCB9D1, .mark = twattila::material_id::MARK_STRAND},
    {.hash = 0x77B993FD, .mark = twattila::material_id::MARK_STRAND_ONE_SIDED},
    {.hash = 0xB8C3E83D, .mark = twattila::material_id::MARK_STRAND_ONE_SIDED},
    {.hash = 0x6EEF4062, .mark = twattila::material_id::MARK_STRAND_ONE_SIDED},
    // Far trees' cards; the campaign's plants and trees.
    {.hash = 0x4D50E1C7, .mark = twattila::material_id::MARK_STRAND},
    {.hash = 0x398BD3DF, .mark = twattila::material_id::MARK_STRAND},
    {.hash = 0xB2585ABA, .mark = twattila::material_id::MARK_STRAND},
    {.hash = 0x924D7813, .mark = twattila::material_id::MARK_STRAND},
    {.hash = 0x819A414C, .mark = twattila::material_id::MARK_STRAND},
    {.hash = 0x4657DA8A, .mark = twattila::material_id::MARK_STRAND},
    // Cloth and sails that light goes through, as their captures' `thin` says, and the symbols drawn on them. None of the six was drawn
    // in ten recorded battles, four of them at sea: the ships' sails there are 1EC6B741 below, thin as well.
    {.hash = 0x772B26FF, .mark = twattila::material_id::MARK_SHEET},
    {.hash = 0x902253FD, .mark = twattila::material_id::MARK_SHEET},
    {.hash = 0xD11B5EC7, .mark = twattila::material_id::MARK_SHEET},
    {.hash = 0x202FA188, .mark = twattila::material_id::MARK_SHEET},
    {.hash = 0xB2CCA764, .mark = twattila::material_id::MARK_SHEET},
    {.hash = 0xE9C34FAB, .mark = twattila::material_id::MARK_SHEET},
    {.hash = 0xB06CB969, .mark = twattila::material_id::MARK_STRAND_ONE_SIDED},
    {.hash = 0x10FE7EBC, .mark = twattila::material_id::MARK_STRAND_ONE_SIDED},
    // The ships' skinned sails, pennants, blocks and tackle: weightedcloth.hlsl's six G-buffer pixel shaders (rt_material_writers.hpp).
    {.hash = 0x11EF5BB2, .mark = twattila::material_id::MARK_STRAND_ONE_SIDED},
    {.hash = 0x1EC6B741, .mark = twattila::material_id::MARK_SHEET},  // the sails, thin in the rays too
    {.hash = 0x56DC88E4, .mark = twattila::material_id::MARK_STRAND_ONE_SIDED},
    {.hash = 0x74AAF9AD, .mark = twattila::material_id::MARK_STRAND_ONE_SIDED},
    {.hash = 0xA1170369, .mark = twattila::material_id::MARK_STRAND_ONE_SIDED},
    {.hash = 0xA1534802, .mark = twattila::material_id::MARK_STRAND_ONE_SIDED},
    // Flags: cloth the game's own simulation writes, with the rigid objects' shader.
    {.hash = 0x347F3DD9, .mark = twattila::material_id::MARK_SHEET, .when_written = true},
    {.hash = 0xD830AD9B, .mark = twattila::material_id::MARK_SHEET, .when_written = true},
    // Soldiers and animals, and the soldiers drawn as cards.
    {.hash = 0x5F9CD405, .mark = twattila::material_id::MARK_UNIT},
    {.hash = 0x0ECFE74C, .mark = twattila::material_id::MARK_UNIT},
    {.hash = 0xDAC80ECC, .mark = twattila::material_id::MARK_UNIT},
    {.hash = 0xC2AA8FDA, .mark = twattila::material_id::MARK_UNIT},
    {.hash = 0xA691CFF4, .mark = twattila::material_id::MARK_UNIT},
    {.hash = 0x372628AB, .mark = twattila::material_id::MARK_UNIT},
    {.hash = 0xEA1AEB0E, .mark = twattila::material_id::MARK_UNIT},
    {.hash = 0x31B66A15, .mark = twattila::material_id::MARK_UNIT},
    {.hash = 0x1B9E7692, .mark = twattila::material_id::MARK_UNIT},
    {.hash = 0xE42AE09F, .mark = twattila::material_id::MARK_UNIT},
}});
#endif

// The screen-space shadows' Light Through Banners: cloth and sails.
constexpr std::array<twattila::screen_space_shadows::ThinShader, 4> THIN_SHADERS = {{
    {.hash = 0x772B26FF},
    {.hash = 0x902253FD},
    {.hash = 0xD11B5EC7},
    {.hash = 0x202FA188},
}};

// What only the campaign map draws: its borders, the shroud's plane, its sea.
constexpr auto CAMPAIGN_SHADERS = WithTwins<1>(std::array<uint32_t, 4>{
    0x0CC96E53, 0xC1B5C13E, twattila::rt_scene::CAMPAIGN_SEA_SHADERS[0], twattila::rt_scene::CAMPAIGN_SEA_SHADERS[1]});
constexpr auto OnCampaignDraw = []<typename Context>(Context&) -> renodx::utils::command_action::CallbackResult<Context> {
  twattila::frame_history::campaign_frames.store(2, std::memory_order_relaxed);
  return {};
};

// Grass Height Distance's fade (grass_fade.hpp): Attila's grass pixel shaders and their TDD twins.
constexpr auto GRASS_FADE_SHADERS = WithTwins<13>(twattila::grass_fade::HASHES);

// Modded Auto Exposure: the scene metered as the game's own luma pass is about to read it (the upscaler's result where that
// runs before the tone mapper, the particles' layer in it). The same scene for the bloom's test switch (bloom_every_pixel.hpp).
constexpr auto EXPOSURE_METER_SHADERS = WithTwins<0>(std::array<uint32_t, 1>{0x781681E4});
constexpr auto OnExposureMeterDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (shader_injection.auto_exposure_highlight_protection == 0.f && !twattila::bloom_every_pixel::asked) return {};
  auto* native = twattila::anti_aliasing::internal::ImmediateContext(command.cmd_list);
  if (native == nullptr) return {};
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> scene;
  native->PSGetShaderResources(0, 1, scene.GetAddressOf());
  if (twattila::bloom_every_pixel::asked) {
    twattila::bloom_every_pixel::Keep(native, scene);
    if (shader_injection.auto_exposure_highlight_protection == 0.f) return {};
  }
  // At 100% the slot holds what the game left there.
  Microsoft::WRL::ComPtr<ID3D11Buffer> share;
  if (twattila::view_share::internal::frame_share_x.load(std::memory_order_relaxed) != 0.f) {
    native->PSGetConstantBuffers(twattila::view_share::internal::SLOT, 1, share.GetAddressOf());
  }
  twattila::scene_exposure::Measure(native, scene.Get(), share.Get(), {.histogram = __exposure_histogram, .shown_white = __exposure_shown_white});
  return {};
};

// The game's points pass (autoexposure00) reads the number at t2: bound with the row off too (null), so the shader never
// reads a view another pass left there.
constexpr UINT SHOWN_WHITE_SLOT = 2;
constexpr auto OnExposurePointsDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = twattila::anti_aliasing::internal::ImmediateContext(command.cmd_list);
  if (native == nullptr) return {};
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> game_view;
  native->PSGetShaderResources(SHOWN_WHITE_SLOT, 1, game_view.GetAddressOf());
  const auto shown_white = twattila::scene_exposure::Take();
  native->PSSetShaderResources(SHOWN_WHITE_SLOT, 1, shown_white.GetAddressOf());
  // The trace's own line of this draw is written after `finalize`: only here are the views the shader reads bound.
  if (twattila::frame_trace::Tracing()) {
    const std::string inputs = twattila::frame_trace::internal::DescribeInputs(
        [native](UINT count, ID3D11ShaderResourceView** views) { native->PSGetShaderResources(0, count, views); });
    twattila::frame_trace::Mark(std::format("exposure points, Modded Auto Exposure {}:{}",
                                            (shader_injection.auto_exposure_highlight_protection == 0.f ? "off" : "on"), inputs));
  }
  return {.post_data = game_view.Detach(), .finalize_callback = [](Context& drawn, const void* data) {
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> kept;
            kept.Attach(static_cast<ID3D11ShaderResourceView*>(const_cast<void*>(data)));
            twattila::anti_aliasing::internal::ImmediateContext(drawn.cmd_list)->PSSetShaderResources(SHOWN_WHITE_SLOT, 1, kept.GetAddressOf());
          }};
};

// The game's exposure for a pass dump (RENODX_TW_PASS_DUMP): the draw that writes the white point (0x00016F65: the last one and
// its four limits) and the bloom's first (0xCB39FE73: its source), as they are bound.
constexpr std::array<uint32_t, 2> EXPOSURE_DUMP_SHADERS = {0x00016F65, 0xCB39FE73};
constexpr auto OnExposureDumpDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = twattila::anti_aliasing::internal::ImmediateContext(command.cmd_list);
  twattila::pass_dump::Begin(native, (command.matched_shader_hash == EXPOSURE_DUMP_SHADERS[0]) ? "game.points" : "game.bloom_source");
  return {};
};

#ifdef TWATTILA_HIT_MATERIALS
// rt_core.hpp Host::take_ground.
void TakeGround(ID3D11DeviceContext* context) {
  namespace terrain = twattila::rt_terrain;
  const auto* shared = twattila::dlaa_bridge::bridge.shared;
  const uint32_t held = (shared != nullptr ? std::atomic_ref(const_cast<uint32_t&>(shared->rt_ground_held)).load(std::memory_order_acquire) : 0u);
  const auto output = terrain::EndFrame(twattila::rt_material::surfaces.RockKeys(), held != 0 && held == twattila::dlaa_bridge::bridge.ground_generation);
  if (!output) {
    twattila::rt_material::surfaces.TakeGround(context, {}, {}, nullptr, {});
    return;
  }
  twattila::rt_material::surfaces.SetRockBlends(output->rock_blends);
  twattila::dlaa_bridge::GroundRequest ground = {
      .send_sums = output->send_sums,
      .generation = output->generation,
      .size = output->size,
      .join = output->join + 1,
      .blends = output->global_blends,
  };
  std::ranges::transform(output->sums, ground.sums.begin(), [](const auto& sum) { return sum.Get(); });
  std::ranges::transform(output->levels, ground.levels.begin(), [](const terrain::Level& level) {
    return std::array{level.centre_x, level.centre_z, level.half_width, level.sign};
  });
  std::array<ID3D11Buffer*, terrain::JOIN_CONSTANTS.size()> constants;
  std::array<ID3D11ShaderResourceView*, terrain::JOIN_MAPS.size()> maps;
  static_assert(maps.size() == twattila::dlaa_bridge::RT_GROUND_MAPS && terrain::LEVELS == twattila::dlaa_bridge::RT_GROUND_LEVELS);
  std::ranges::transform(output->inputs.constants, constants.begin(), [](const auto& buffer) { return buffer.Get(); });
  std::ranges::transform(output->inputs.maps, maps.begin(), [](const auto& view) { return view.Get(); });
  twattila::rt_material::surfaces.TakeGround(context, ground, constants, output->sea.Get(), maps);
}
#endif

// Grass Dump (graphics_hooks.hpp): the grass draws' instance rows in the two frames after the dumped scrub update.
constexpr std::array<uint32_t, 2> GRASS_VERTEX_SHADERS = {0xF3741248, 0x01FA9CDE};
constexpr auto OnGrassDumpDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!twattila::graphics_hooks::GrassDumpReadsRows()) return {};
  if constexpr (requires { command.arguments.index_count; }) {
    twattila::graphics_hooks::AddGrassDumpRows(reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native()),
                                               {.vertex_shader = command.matched_shader_hash,
                                                .indexed = true,
                                                .count = command.arguments.index_count,
                                                .instances = command.arguments.instance_count,
                                                .first = command.arguments.first_index,
                                                .base_vertex = command.arguments.vertex_offset,
                                                .first_instance = command.arguments.first_instance});
  } else if constexpr (requires { command.arguments.vertex_count; }) {
    twattila::graphics_hooks::AddGrassDumpRows(reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native()),
                                               {.vertex_shader = command.matched_shader_hash,
                                                .count = command.arguments.vertex_count,
                                                .instances = command.arguments.instance_count,
                                                .first = command.arguments.first_vertex,
                                                .first_instance = command.arguments.first_instance});
  }
  return {};
};

// Light Through Foliage: grass and leaves (SCENE_SHADERS), and what the game draws after them. Not the rigid objects alone: with none
// in view the frame had no copy of the foliage's depth and the row did nothing. Not the sky (0x96D6C288): the sun, whose shadows need the
// copy, is drawn before it.
constexpr std::array<uint32_t, 5> FOLIAGE_VERTEX_SHADERS = {0x46C616F0, 0x5B880546, 0xCABCB9D1, 0xF3741248, 0x01FA9CDE};
constexpr auto AFTER_FOLIAGE_VERTEX_SHADERS = WithTwins<11>(std::array<uint32_t, 18>{
    0x347F3DD9, 0xD830AD9B, 0xB06CB969, 0x10FE7EBC,  // rigid objects
    0x4D50E1C7, 0x398BD3DF, 0xB2585ABA,              // far trees' cards (Shader Model 4, 4.1, 5)
    0x1B9E7692, 0xE42AE09F,                          // sprite soldiers (4, 4.1)
    0x8D0D26B9,                                      // ropes the CPU makes
    0x5F9CD405, 0x0ECFE74C, 0xDAC80ECC, 0xC2AA8FDA,  // soldiers (4)
    0xA691CFF4, 0x372628AB, 0xEA1AEB0E, 0x31B66A15,  // soldiers under the game's MSAA (4.1)
});

bool configured = false;
bool attached = false;
bool addon_registered = false;

// The rigid meshes' G-buffer pixel shaders that clip at t0's alpha, s_diffuse_map.w < 0.5 as the shadow pass's F79BFB14 does:
// the rigid* ps30_gbuffer_alpha_test* and ps30_gbuffer_shroud builds and blood.pack's ps30_gbuffer_unlit (54), and The Dawnless
// Days' own builds of them (38, Thrones of Britannia's bytes; ED1DF335's is in TDD_TWINS). The game's MSAA ones left out: nothing
// is traced then.
constexpr auto RIGID_CUT_OUT_PIXEL_SHADERS = WithTwins<1>(std::array<uint32_t, 92>{
    0x0069F57A, 0x066ED02C, 0x09498A96, 0x0A8BBC5F, 0x0B2E4EF3, 0x16E43D59, 0x1733561B, 0x1AC82C71, 0x1C00E2A7, 0x24B20769,
    0x28A81CD9, 0x2FCED6CB, 0x3396177D, 0x3C06254D, 0x3C1933B5, 0x3C9421DE, 0x3ECE23B2, 0x3EF5FA61, 0x44DC5130, 0x45C72D95,
    0x5560D020, 0x55DD232B, 0x5B1C190B, 0x6271F240, 0x63770DE9, 0x6A12625A, 0x6F37D4B5, 0x747C526F, 0x74A3660B, 0x77EB1C4C,
    0x78FC6631, 0x7BC34D3D, 0x7CD688A6, 0x82339694, 0x8CAC9102, 0x9D4B9483, 0xA2FDC7F0, 0xA2FFDE1A, 0xA4B53502, 0xABA095DC,
    0xB1DE96D0, 0xB73E79EA, 0xB86CB3E9, 0xBE73BF09, 0xC000EF5D, 0xC52BDF44, 0xCEC593C4, 0xD31C766E, 0xD647EB4D, 0xDDF8DF8D,
    0xED1DF335, 0xFB375073, 0xFE75A608, 0xFF8F4ECD,
    // The Dawnless Days'
    0x0056B78C, 0x01ACD6C2, 0x0E5307A6, 0x1510CB48, 0x1EE6AEC5, 0x21398457, 0x23757057, 0x2402AF6E, 0x242A1BF7, 0x2A0DA9AE,
    0x3629E93B, 0x45D2BF7F, 0x4B7ECF95, 0x4D25E7A7, 0x525E78EA, 0x56DE86E2, 0x5956D876, 0x59E5F1B0, 0x661E61E8, 0x6D717B4A,
    0x77CB4EED, 0x789B6AA8, 0x7CBAFFD5, 0x84994418, 0x8B6D36E6, 0x8C335013, 0x8CFC9F30, 0xA130A3B1, 0xA2AA8862, 0xA3BE1B1A,
    0xB80057C6, 0xBB4B5936, 0xBB883B12, 0xC2218373, 0xC650CB59, 0xCA9A7075, 0xDC717A92, 0xE9F95198,
});

// TDD_TWINS: 38 distinct pairs, no twin one of their game hashes, every twin in a table (WithTwins checks each table
// for a hash twice).
static_assert(DistinctHashes<&ShaderTwin::game>(TDD_TWINS) && DistinctHashes<&ShaderTwin::twin>(TDD_TWINS));
static_assert(std::ranges::all_of(TDD_TWINS, [](const ShaderTwin& pair) {
  const auto listed = [&pair](const auto& table, auto hash) {
    return std::ranges::find(table, pair.twin, hash) != table.end();
  };
  return std::ranges::find(TDD_TWINS, pair.twin, &ShaderTwin::game) == TDD_TWINS.end()
         && (listed(SCENE_SHADERS, &twattila::rt_scene::SceneShader::hash)
             || listed(MOTION_SHADERS, &twattila::anti_aliasing::MotionShader::hash)
             || listed(RENDER_SCALE_READS, &twattila::view_share::RegionRead::shader_hash)
             || listed(RIGID_CUT_OUT_PIXEL_SHADERS, std::identity{})
             || listed(CAMPAIGN_SHADERS, std::identity{}) || listed(GRASS_FADE_SHADERS, std::identity{})
             || listed(SCENE_LATE_DRAWS, std::identity{}));
}));

// The units' G-buffer pixel shaders that clip at t0's alpha (weighted ps30_gbuffer without noclip; names.tsv; with the
// three weightedcloth / unlit builds the every-shader census found clipping the same way, s_diffuse_map.w < 128 / 255:
// 56DC88E4, 11EF5BB2, 8D6387CF), and the 78 weighted* ps30_alpha_overlay* builds without no_clip (data.pack and
// blood.pack), which clip the same way at the same TEXCOORD1 (the every-shader census with the packs' load order; as
// Rome II's 16 overlays), sorted.
constexpr std::array<uint32_t, 173> UNIT_CUT_OUT_PIXEL_SHADERS = {
    0x015AD59B, 0x04451F97, 0x07700A52, 0x078FE2F8, 0x07DCA411, 0x092FAE7D, 0x097C0557, 0x0C1441BA, 0x0C6FF9DE, 0x0CB448B3,
    0x0E00C067, 0x0EAAD6EB, 0x1124A46A, 0x11CD57DD, 0x11EF5BB2, 0x12081839, 0x12291E8C, 0x1259BC90, 0x15EBF085, 0x19966608,
    0x1BD2532B, 0x1E121C2E, 0x1EB29E95, 0x20C7AB1F, 0x219270C4, 0x220C5180, 0x23869AD2, 0x239963D1, 0x24C09B83, 0x28C3EAD4,
    0x29482F73, 0x2B7D2720, 0x2C3EA513, 0x2D4B1E78, 0x2F59B3DA, 0x3072A419, 0x36BB9835, 0x3782B858, 0x3A167B50, 0x3BAC2000,
    0x3BCC202B, 0x3BD3FC99, 0x3CCD1397, 0x3D7ED953, 0x3E979AE9, 0x3EA5229E, 0x4023DBDD, 0x40593CDB, 0x43EC76D7, 0x442988B6,
    0x46547955, 0x4918D429, 0x4992C5CE, 0x4E6D3D9E, 0x4E9EDE79, 0x527791AB, 0x55F022C1, 0x56DC88E4, 0x58BCF4AE, 0x5977C8B8,
    0x59F3A5EA, 0x5B71BC1A, 0x5B7A9F80, 0x5B9EF6B7, 0x5C18A800, 0x5FEC953E, 0x61CD6092, 0x63F40745, 0x65DC0B7E, 0x67F86BAC,
    0x6E64205F, 0x6EC2D95F, 0x71D487DD, 0x742B695C, 0x77D58A8A, 0x78353FCE, 0x78AE5DCD, 0x7AC17F0A, 0x7B01A295, 0x7D6AFE41,
    0x7EBCAFF6, 0x7FC75DDD, 0x82DB0019, 0x82FF1DB5, 0x8326562F, 0x8524F338, 0x866DF6AB, 0x879A8AFD, 0x8A031046, 0x8A1DBDD5,
    0x8C501D38, 0x8C95C43E, 0x8D6387CF, 0x8D8F67DE, 0x8E5C9F91, 0x8FCC1EE1, 0x9013700A, 0x920E9860, 0x92511344, 0x93C95E3C,
    0x940D83F4, 0x95BD2B3D, 0x976EFD11, 0x9A0630CE, 0x9C38C3D8, 0x9C96DEF7, 0x9D2D0AFB, 0x9D5903B6, 0x9EF52CAC, 0x9FEE0B31,
    0xA01EEF45, 0xA068543A, 0xA0F08261, 0xA12185D9, 0xA482BA91, 0xA4C87797, 0xA5BF6893, 0xAE3909C8, 0xB118F4ED, 0xB24AC247,
    0xB866973E, 0xBA2A6179, 0xBB381C44, 0xBBF672F7, 0xBD1FC9B6, 0xBE51C839, 0xBFB25FDD, 0xC0390DD0, 0xC1822803, 0xC3057069,
    0xC3144AD4, 0xC3728871, 0xC37715D0, 0xC46D0250, 0xC4C388AC, 0xC5E213AC, 0xC64A7A31, 0xC80E6A39, 0xC85DD331, 0xCACD9B8E,
    0xCCA38E54, 0xD2C68515, 0xD5668711, 0xD5DC3322, 0xD6202857, 0xD6662874, 0xD672D7D0, 0xD876E31E, 0xD993F70E, 0xDB17E286,
    0xDBDF97DD, 0xDBE508A2, 0xDC1F39FD, 0xDCC30AB7, 0xDCF264B9, 0xDD85EE06, 0xDE99991C, 0xDEBD1020, 0xE0D9788D, 0xE39EBF7B,
    0xE5A5F801, 0xE5A7FEE6, 0xE7AE71FE, 0xE91382B4, 0xEBD63231, 0xED40D015, 0xEDBF9EC6, 0xEDCD6CC3, 0xF73222D6, 0xF8EF474B,
    0xFBD501F7, 0xFF1C02CC, 0xFF9A9D05};

// The water shaders write their wave's normal for Ray Reconstruction (water_effects.hpp PatchWaveNormal) in 64-bit Attila alone.
constexpr auto RIVER_BEND = (ATTILA64 ? twattila::water_effects::Bend::RIVER : twattila::water_effects::Bend::NONE);
constexpr auto SEA_BEND = (ATTILA64 ? twattila::water_effects::Bend::SEA : twattila::water_effects::Bend::NONE);

// Water Caustics' default: in 64-bit Attila the light through the game's own waves (water_light.hpp), as bright as it is (ATN 2026-12-26);
// else the tile (water_effects.hpp), at half its strength.
constexpr float WATER_CAUSTICS_DEFAULT = (ATTILA64 ? 1.f : 0.5f);

// The interface's shaders that get their 0..1 limit back (twattila/ui_limit.hpp).
constexpr std::array<uint32_t, 11> UI_LIMIT_SHADERS = {
    0x5EB191DF,  // ring around a round button
    0x55DB8579,  // sepia
    0x160BE6A2,  // drop shadow
    0x4C4D9678,  // greyscale behind a mask
    0x6B996247,  // fading picture, without its own alpha
    0x6BFB51E7,  // one colour
    0x97792B71,  // greyscale
    0xA7575FB6,  // fading picture
    0xAF03C7F8,  // vertical colour spread
    0xE1FF9292,  // text outline
    0xF6E30595,  // fading greyscale
};

// The campaign's rivers (1B25BD46) are no water in the view: painted into a map overlay, nothing under them to see.
constexpr std::array<twattila::water_effects::WaterShader, 18> WATER_SHADERS = {{
    {.hash = 0x2E9F5935, .lighting_slot = 2, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = RIVER_BEND},  // battle river
    {.hash = 0xC9FBACCB, .lighting_slot = 2, .world_input = 3, .refraction_slot = 2, .bed_depth_slot = 3, .bend = RIVER_BEND},  // battle plane, Water Quality Ultra
    {.hash = 0x2E69BF8E, .lighting_slot = 1, .world_input = 3, .refraction_slot = 2, .bed_depth_slot = 3, .bend = RIVER_BEND},  // placed water meshes; the plane below Ultra
    {.hash = 0x2BD86A89, .lighting_slot = 2, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 3, .bend = SEA_BEND},  // battle sea, high / ultra
    {.hash = 0x108F6C71, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2, .bend = SEA_BEND},  // battle sea, medium
    {.hash = 0x301DB1B5, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2},  // battle sea, low
    {.hash = 0x05A111E1, .lighting_slot = 2, .world_input = 3, .refraction_slot = 6, .caustics = false, .bed_depth_slot = 4, .sea_slot = 4, .bend = SEA_BEND},  // campaign sea
    {.hash = 0x450F6992, .lighting_slot = 1, .world_input = 3, .refraction_slot = 6, .caustics = false, .bed_depth_slot = 4, .sea_slot = 3},  // campaign sea, low
    {.hash = 0x197D701E, .lighting_slot = 1, .world_input = 3, .refraction_slot = 6, .caustics = false, .bed_depth_slot = 4, .sea_slot = 3, .bend = SEA_BEND},  // campaign lake
    // Without shadows.
    {.hash = 0x52228234, .lighting_slot = 1, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = RIVER_BEND},
    {.hash = 0x5CB9A865, .lighting_slot = 1, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = RIVER_BEND},
    {.hash = 0x6583F5D8, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2, .bend = SEA_BEND},
    {.hash = 0x33758F15, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2},
    {.hash = 0xE928D4B8, .lighting_slot = 1, .world_input = 3, .refraction_slot = 6, .caustics = false, .bed_depth_slot = 4, .sea_slot = 3, .bend = SEA_BEND},
    {.hash = 0xA140EFBA, .lighting_slot = 1, .world_input = 3, .refraction_slot = 6, .caustics = false, .bed_depth_slot = 4, .sea_slot = 3},
    // Shader Model 4.1 (the game's setting gfx_shadermodel 2): the same instructions as 108F6C71, 301DB1B5 and 450F6992.
    {.hash = 0xBEFDC3F9, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2, .bend = SEA_BEND},  // battle sea, medium
    {.hash = 0x333ECE21, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2},  // battle sea, low
    {.hash = 0x370647E9, .lighting_slot = 1, .world_input = 3, .refraction_slot = 6, .caustics = false, .bed_depth_slot = 4, .sea_slot = 3},  // campaign sea, low
}};

// The port's other renderers (its OpenGL fallback, a D3D12 route) are left alone: this add-on's handlers are D3D11-only
// (OnPresent's casts would crash there). Logged once per API.
inline bool StandsDown(reshade::api::device* device) {
  const reshade::api::device_api api = device->get_api();
  if (api == reshade::api::device_api::d3d11) return false;
  const uint32_t bit = 1u << ((static_cast<uint32_t>(api) >> 12) & 31u);
  if ((stood_down_apis.fetch_or(bit) & bit) == 0) {
    const char* name = "unknown";
    switch (api) {
      case reshade::api::device_api::d3d9:   name = "d3d9"; break;
      case reshade::api::device_api::d3d10:  name = "d3d10"; break;
      case reshade::api::device_api::d3d12:  name = "d3d12"; break;
      case reshade::api::device_api::opengl: name = "opengl"; break;
      case reshade::api::device_api::vulkan: name = "vulkan"; break;
      default:                               break;
    }
    renodx::utils::log::i("[Total War] 64-bit Attila: a ", name, " device: the add-on leaves it alone");
  }
  return true;
}

// The port's loader draws the frame into its own RGBA8 picture and copies it into buffer 0: the picture plays the swap
// chain's part, so its clone turns on at its first copy (by resource: every view of it follows). The frame drawn before
// that copy went to the 8-bit picture: one black frame per picture.
inline bool OnCopyPresentPicture(reshade::api::command_list* cmd_list, reshade::api::resource source, reshade::api::resource dest) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11 || source.handle == 0u || dest.handle == 0u) return false;
  bool to_swap_chain = false;
  bool dest_clone_on = false;
  reshade::api::resource_desc dest_desc = {};
  renodx::utils::resource::GetResourceInfo(dest, [&](const renodx::utils::resource::ResourceInfo& info) {
    to_swap_chain = info.is_swap_chain;
    dest_clone_on = info.clone_enabled;
    dest_desc = info.desc;
  });
  if (!to_swap_chain) return false;
  twattila::frame_generation::EndHud();
  reshade::api::resource source_clone = {0u};
  reshade::api::resource_desc desc = {};
  reshade::api::resource_desc clone_desc = {};
  renodx::utils::resource::GetResourceInfo(source, [&](const renodx::utils::resource::ResourceInfo& info) {
    if (info.clone_enabled) source_clone = info.clone;
    desc = info.desc;
    clone_desc = info.clone_desc;
  });
  if (source_clone.handle == 0u) {
    renodx::utils::resource::ResourceUpgradeInfo* target = nullptr;
    source_clone = renodx::utils::resource::upgrade::GetResourceClone(
        source, {.require_enabled = false, .allow_create = true, .activate = true}, &target);
    renodx::utils::resource::GetResourceInfo(source, [&clone_desc](const renodx::utils::resource::ResourceInfo& info) {
      clone_desc = info.clone_desc;
    });
    if (target != nullptr) {
      if (present_picture.exchange(source.handle) != source.handle) {
        renodx::utils::log::i("[Total War] 64-bit Attila: the game's picture upgraded (", desc.texture.width, "x", desc.texture.height, ")");
      }
    } else if (!picture_warned.exchange(true)) {
      renodx::utils::log::w("[Total War] 64-bit Attila: the game's picture (format ", static_cast<uint32_t>(desc.texture.format), ", ",
                            desc.texture.width, "x", desc.texture.height, ") has no upgrade: the HDR output stays black");
    }
  }
  // utils copies next: HDR10 / SDR clone to clone; scRGB the picture's clone into the real RGBA16F buffer 0 (its clone,
  // the swap chain pass's copy, is off and left alone). Only when another add-on's utils copies (the first RenoDX add-on
  // loaded handles the events, for example a DevKit built before f3dc754dd) does the copy also happen here: that one may
  // copy into the pass's copy, which the pass then overwrites with the real buffer (black). Only into a buffer the copy is
  // valid for (RGBA16F, the clone's size); any other is left to utils.
  const bool same_layout = dest_desc.texture.format == reshade::api::format::r16g16b16a16_float
                           && dest_desc.texture.width == clone_desc.texture.width
                           && dest_desc.texture.height == clone_desc.texture.height;
  if (!dest_clone_on && source_clone.handle != 0u && same_layout
      && !renodx::utils::resource::upgrade::shared.IsEventHandler()) {
    cmd_list->copy_resource(source_clone, dest);
    return true;
  }
  return false;
}

// The loader frees its picture right before it makes the next (mode change, new window), which can get the same handle:
// forgotten here, the next picture is logged and its overlay found.
inline void OnDestroyPresentPicture(reshade::api::device* /*device*/, reshade::api::resource resource) {
  uint64_t picture = resource.handle;
  present_picture.compare_exchange_strong(picture, 0u);
}

// The loader's 8-bit overlay (the frame-rate number, the Discord button) comes as 4-byte rows: into buffer 0 after the
// copy (1.3.20) or into the picture before it (the fixed loader). Under the add-on both are RGBA16F there (their clones, or
// scRGB's real buffer), 8 bytes a pixel: the rows are converted, else scRGB reads past them and HDR10 / SDR lose them. No
// gamma change: the swap chain pass decodes the frame's encoding and applies the UI brightness.
inline bool OnUpdateOverlay(reshade::api::device* device, const reshade::api::subresource_data& data, reshade::api::resource dest,
                            uint32_t dest_subresource, const reshade::api::subresource_box* dest_box) {
  if (dest_box == nullptr || dest_subresource != 0 || data.data == nullptr) return false;
  // An empty or inverted box (D3D11: nothing written).
  if (dest_box->right <= dest_box->left || dest_box->bottom <= dest_box->top) return false;
  const uint32_t width = dest_box->right - dest_box->left;
  const uint32_t height = dest_box->bottom - dest_box->top;
  if (data.row_pitch != 4 * width || device->get_api() != reshade::api::device_api::d3d11) return false;
  // The fixed loader's target is the picture (before the copy), 1.3.20's buffer 0 (after it).
  const bool to_picture = dest.handle == present_picture.load(std::memory_order_relaxed);
  bool to_swap_chain = false;
  reshade::api::resource target = dest;
  reshade::api::format format = reshade::api::format::unknown;
  renodx::utils::resource::GetResourceInfo(dest, [&](const renodx::utils::resource::ResourceInfo& info) {
    to_swap_chain = info.is_swap_chain;
    if (info.clone_enabled && info.clone.handle != 0u) {
      target = info.clone;
      format = info.clone_desc.texture.format;
    } else {
      format = info.desc.texture.format;
    }
  });
  if ((!to_picture && !to_swap_chain) || format != reshade::api::format::r16g16b16a16_float) return false;
  static const std::array<uint16_t, 256> HALVES = [] {
    std::array<uint16_t, 256> halves = {};
    for (size_t value = 0; value < halves.size(); ++value) {
      halves[value] = renodx::utils::float16::Encode(static_cast<float>(value) / 255.f);
    }
    return halves;
  }();
  // Tight rows (row pitch = 4 * width): one byte a channel, in order.
  const std::span bytes(static_cast<const uint8_t*>(data.data), size_t{width} * height * 4);
  std::vector<uint16_t> rows(bytes.size());
  std::ranges::transform(bytes, rows.begin(), [](uint8_t value) { return HALVES[value]; });
  if (to_picture) {
    // The loader's box covers what lies under it: no scene shows through (frame_generation.hpp HudLayer).
    for (size_t pixel = 0; pixel < rows.size(); pixel += 4) {
      rows[pixel + 3] = HALVES[255];
    }
  }
  device->update_texture_region({.data = rows.data(), .row_pitch = 8 * width, .slice_pitch = 8 * width * height}, target, 0, dest_box);
  if (to_picture) {
    if (!picture_overlay_logged.exchange(true)) {
      renodx::utils::log::i("[Total War] 64-bit Attila: the loader's 8-bit overlay converted (picture)");
    }
  } else if (!buffer_overlay_logged.exchange(true)) {
    renodx::utils::log::i("[Total War] 64-bit Attila: the loader's 8-bit overlay converted (buffer)");
  }
  return true;
}

}  // namespace

// Lifecycle /////////////////////////////////////////////////////////////////////////////////////////////////////////////////

void OnInitSwapchain(reshade::api::swapchain* swapchain, bool resize) {
  if constexpr (ATTILA64) {
    // A resized chain still names the output of its start (Microsoft: stale once the display changed): Follow's value stays.
    if (resize || StandsDown(swapchain->get_device())) return;
  }
  twattila::display_peak::Follow(renodx::utils::swapchain::GetPeakNits(swapchain));

  // settings[3]->default_value = renodx::utils::swapchain::ComputeReferenceWhite(peak.value());
}

// The shadow map size and cascades, before the game builds its shadows.
void OnInitDevice(reshade::api::device* device) {
  if constexpr (ATTILA64) {
    if (StandsDown(device)) return;
    // The plugin publishes its block before the game's device: this is the normal lookup (and shadow_pass's install),
    // the first present the fallback.
    if (twattila::attila64_plugin_link::Result() == twattila::attila64_plugin_link::Found::PENDING) {
      twattila::attila64_plugin_link::Lookup(false);
    }
    // The shadow map size and cascades patch the 32-bit game's code: never on the port.
    return;
  }
  if (shadow_size_locked) return;
  twattila::graphics_hooks::shadow_map::Install(
      std::exp2(shadow_map_size),
      TwoShadowCascades(twattila::rt_scene::SettingsOf(rt_sliders, aa_sliders, shader_injection.light_bounce_strength)));
}

void OnPresent(reshade::api::command_queue* queue, reshade::api::swapchain* swapchain, const reshade::api::rect*,
               const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  if constexpr (ATTILA64) {
    if (StandsDown(queue->get_device())) return;
  }
  // The bench's RENODX_TW_GAME_CPUS, else the count cpu_sets reads. value_or always evaluates its argument, so cpu_sets::Update
  // (Keep Render Core Free and the count's reads) runs every present either way: never move it into a branch that may skip it.
  // The port: cpu_sets' Keep Render Core Free off (it moves the 32-bit game's threads; the port's row is the engine
  // plugin's render core); the count's reads stay.
  const uint32_t game_cpus = game_cpus_env.value_or(twattila::cpu_sets::Update(!ATTILA64 && keep_render_core_row != 0.f, GAME_THREAD_MODULES));
  const bool fewer_constant_uploads = fewer_constant_uploads_row != 0.f;
  renodx::mods::shader::use_native_d3d11_injection.store(fewer_constant_uploads, std::memory_order_relaxed);
  if constexpr (ATTILA64) {
    if (fewer_constant_uploads && !fewer_constant_uploads_logged.exchange(true)) {
      renodx::utils::log::i("[Total War] Fewer Constant Uploads: on.");
    }
  }
  if constexpr (!ATTILA64) {
    // A traced frame's full-ring line waits (its own work fills the ring).
    if (queue->get_device()->get_api() == reshade::api::device_api::d3d11) {
      auto* context = reinterpret_cast<ID3D11DeviceContext*>(queue->get_immediate_command_list()->get_native());
      const bool traced = twattila::frame_trace::Tracing()
                          || twattila::frame_trace::MapTraceRecording();
      twattila::buffer_pool::Update(context, fewer_driver_waits_row != 0.f, traced);
    }
  }
  talesofarise::pixel_trace::OnPresent(queue);
  if (auto& campaign_frames = twattila::frame_history::campaign_frames; campaign_frames.load(std::memory_order_relaxed) != 0) {
    campaign_frames.fetch_sub(1, std::memory_order_relaxed);
  }
  // FSR's view-space unit (Shared::metres_per_unit), as Warhammer III's: a campaign unit is 1 / campaign_metre metres.
  twattila::dlaa_bridge::bridge.metres_per_unit = 1.f / twattila::rt_scene::RangeScale();
  shader_injection.units_per_metre = twattila::rt_scene::RangeScale();
#if defined(RENODX_TW_TEST_ONE_MARCH)
  twattila::light_bounce::internal::one_mask = (twattila::light_bounce::internal::one_march_row != 0.f ? 3 : 0);
#endif
  auto bounce_sliders = twattila::lighting_settings::LightBounceSliders(shader_injection);
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Traced light has no strength: it is the albedo times what arrives [NV: RTXPT 1.9.0 DeferredLightingCombine.hlsl:44-68]. The
  // row's value waits for GT-VBGI.
  if (bounce_sliders.strength > 0.f && twattila::rt_scene::PathsTraced(rt_sliders) && twattila::feature_settings::Upscaling(aa_sliders)) {
    bounce_sliders.strength = 1.f;
  }
#endif
  twattila::light_bounce::Update(swapchain, bounce_sliders);
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Our AO on the game's ambient in RTXPT's multi-bounce form with no bounce traced (Global Illumination Off alone).
  twattila::rt_scene::multi_bounce_ao = shader_injection.light_bounce_strength == 0.f;
#endif
  twattila::particle_layer::Update(swapchain);
  if constexpr (ATTILA64) {
    twattila::water_light::OnPresent();
    twattila::water_builds::OnPresent();
    twattila::grass_once::OnPresent();
  }
  // Before any setting is read this frame: DLSS never starts on another vendor's GPU, a saved DLSS or a preset's is XeSS
  // on Intel's, else FSR.
  twattila::dlaa_bridge::ReadGpuVendor(reinterpret_cast<ID3D11Device*>(swapchain->get_device()->get_native()));
  twattila::graphics_page::RunLevelRule();
  if (aa_sliders.method == 5.f && !twattila::dlaa_bridge::OnNvidia()) {
    renodx::utils::settings::UpdateSettings({{"AntiAliasing", (twattila::dlaa_bridge::gpu_vendor == 0x8086 ? 7.f : 6.f)}});
  }
  twattila::rt_scene::Settings rt_settings = twattila::rt_scene::SettingsOf(rt_sliders, aa_sliders, shader_injection.light_bounce_strength);
  twattila::texture_lod_bias::SetWrappingTrilinear(lod_bias_trilinear_row != 0.f);
  // Ray-traced shadows replace the screen-space ones too.
  auto sss_settings = twattila::feature_settings::SssSettings(sss_sliders);
  // Theirs once they shadow the sun: where the rays can not run, these stay.
  sss_settings.enabled = sss_settings.enabled && !(rt_settings.sun_shadows && rays_shadow_the_sun);
  twattila::screen_space_shadows::Update(swapchain, sss_settings);
  rt_settings.strong_smoke_torches = ATTILA64 && shader_injection.smoke_torch_level != 0.f;
  rt_settings.smoke_brightness = shader_injection.vfxbasebrightness;
  // The rays bring their own smoke; at Smoke Shadow Quality's Shadow Map it comes from the map.
  auto smoke_map_settings = smoke_map_sliders;
  smoke_map_settings.strength = twattila::rt_scene::SmokeMapStrength(&rt_settings, smoke_map_settings.strength);
  twattila::smoke_map::Update(smoke_map_settings);
  // Ray Reconstruction is the only denoiser: the reflections' denoiser (and its history) off under it.
  twattila::feature_settings::UpdateSsr(&shader_injection, (twattila::dlaa_bridge::bridge.reconstructing || twattila::dlaa_bridge::bridge.nrd_reflections) ? 0.f : ssr_denoiser,
                                        twattila::dlaa_bridge::bridge.reconstructing, ATTILA64);
#if defined(RENODX_TW_TRACED_GI_FORM)
  const auto reflection_method = static_cast<twattila::ssr_nvidia::Method>(shader_injection.ssr_hierarchical);
  // AMD's: 4, 2 or 1 of each 2 x 2 pixels; its denoiser off under Ray Reconstruction.
  twattila::ssr_nvidia::Update(
      reflection_method, shader_injection.ssr_quality,
      {.samples_per_quad = 4u >> static_cast<uint32_t>(twattila::feature_settings::ReflectionRays(shader_injection.ssr_rays, twattila::dlaa_bridge::bridge.reconstructing)),
       .denoise = ssr_denoiser != 0.f && !twattila::dlaa_bridge::bridge.reconstructing,
       .units_per_metre = shader_injection.units_per_metre},
      rt_sliders.reflection_material == 0.f);
  twattila::battle_fog::Update(rt_sliders.reflection_fog != 0.f && reflection_method != twattila::ssr_nvidia::Method::GAME, shader_injection.fog_strength);
  // Ray Reconstruction's guide holds the roughness the reflections were blurred by [NV: RTXPT PrepareGuideBuffers.hlsl:44-50].
  rt_settings.screen_chain = reflection_method != twattila::ssr_nvidia::Method::GAME && !rt_settings.reflections && twattila::dlaa_bridge::bridge.reconstructing;
  rt_settings.reflection_squared_lobe = rt_settings.reflection_squared_lobe || rt_settings.screen_chain;
#endif
  twattila::grass_fade::Update(shader_injection.grass_height_distance);
  twattila::fog_layers::Update(shader_injection.fog_strength);
#ifdef TWATTILA_HIT_MATERIALS
  twattila::rt_material::surfaces.grass_fade = (1.f / twattila::grass_fade::internal::height_distance) - 1.f;
  twattila::rt_material::surfaces.leaf_light = rt_sliders.leaf_light * 0.01f;
#endif
#if defined(RENODX_TW_TRACED_GI_FORM)
  shader_injection.reflection_occlusion = 1.f;  // whole wherever it is traced (rt_scene.hpp SettingsOf)
#else
  // Path-Traced Reflection Occlusion: the specular occlusion traced for the reflections under Path-Traced Ambient (its own
  // row keeps it whole).
  // Not under whole reflections, whose rays bring what it stands for.
  const bool reflections_occluded = rt_settings.path_ambient && !rt_settings.specular_occlusion && path_reflection_occlusion > 0.f
                                    && !(rt_settings.reflections && rt_settings.reflection_squared_lobe);
  rt_settings.specular_occlusion = rt_settings.specular_occlusion || reflections_occluded;
  shader_injection.reflection_occlusion = reflections_occluded ? path_reflection_occlusion : 1.f;
#endif
  if constexpr (ATTILA64) {
    twattila::late_light::OnPresent();
    twattila::see_through::OnPresent();
#ifdef TWATTILA_HIT_MATERIALS
    twattila::see_through_capture::OnPresent();
#endif
  }
#if defined(RENODX_TW_TRACED_GI_FORM)
  twattila::borrowed_ground::OnPresent();
#endif
  twattila::rt_scene::Update(rt_settings);
  if (const auto answer = twattila::rt_scene::RaysShadowTheSun(); answer.value_or(rays_shadow_the_sun) != rays_shadow_the_sun) {
    rays_shadow_the_sun = *answer;
    reshade::set_config_value(nullptr, "Attila", "RaysShadowTheSun", rays_shadow_the_sun);
  }
  // Ray-traced or path-traced ambient occlusion in place of the game's and GT-VBAO (theirs not drawn: their cost saved;
  // under Path-Traced Ambient they stacked on it, ATN's debug29).
  shader_injection.rt_ambient_alone = twattila::rt_scene::AmbientReplaced() ? 1.f : 0.f;
  auto aa_settings = twattila::feature_settings::AaSettings(aa_sliders);
  aa_settings.sdr_output = shader_injection.swap_chain_encoding == 2.f;
  aa_settings.main_focal = small_soldiers_as_sprites != 0.f;
  // The AO, reflections, Light Bounce and particle histories start again on a camera cut under every method (a fix).
  aa_settings.camera_cut = true;
  aa_settings.warm_ahead = ATTILA64;
  aa_settings.render_size_inputs = ATTILA64;
  aa_settings.frame_gamma = TW_FRAME_GAMMA;
  // t00 writes linear in every mode, SDR too (rrbi_ G0): every hdr_to_screen (t01-t08) encodes after it.
  aa_settings.linear_frame = true;
  if (!twattila::anti_aliasing::HostSharpens(aa_settings.method) || aa_settings.dlss_sharpness == 0.f) twattila::nis_sharpen::Release();
  aa_settings.motion_format = (motion_precision_row == 0.f ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R16G16_FLOAT);
  if constexpr (ATTILA64) {
    twattila::object_motion::SetFetchVertices(fetch_soldier_vertices_row != 0.f);
    // Under water in the shared paths NVIDIA's alone: its share of the guide is taken out again for what the water mirrors (dlaa_helper/rr_psr.hlsl).
    aa_settings.water_guide = twattila::anti_aliasing::WATER_GUIDE_NVIDIA;
    aa_settings.color_before_transparency = color_before_row != 0.f;
    aa_settings.shine_detail = shine_detail_row != 0.f;
    // The water is Ray Reconstruction's surface, with what shows through it, with and without its own rays.
    aa_settings.late_guides = true;
    // The water's own sun shadow (late_light.hpp): its textures in the bridge.
    aa_settings.late_light = rt_settings.shadows_only;
    aa_settings.late_bounce = rt_settings.light_bounce && rt_settings.path_tracing && twattila::surface_export::Asked();
    aa_settings.late_reflection = rt_settings.reflections && twattila::surface_export::Asked();
    aa_settings.late_torches = rt_settings.local_lights && rt_settings.torch_di && twattila::surface_export::Asked();
    // The layers' one path is the Light Bounce's (dlaa_helper/rt_see_through.hlsl).
    aa_settings.see_through = rt_settings.light_bounce && rt_settings.path_tracing && twattila::see_through::Test() == twattila::see_through::Asked::RAYS;
    aa_settings.bounce_textures = rt_settings.light_bounce || rt_settings.reflections;
    aa_settings.light_mask = rt_settings.local_lights;
    aa_settings.tint = rt_settings.coloured_shadows || rt_settings.sun_through_sheets;
  }
  twattila::rt_scene::Configure(rt_settings, &aa_settings);
  twattila::anti_aliasing::Update(swapchain, aa_settings);
  if (twattila::anti_aliasing::SetWillChange(swapchain)) {
    // Before all that ask for the next frame's AO and casters.
    twattila::rt_scene::DropTrace();
    shader_injection.rt_ambient_alone = twattila::rt_scene::AmbientReplaced() ? 1.f : 0.f;
  }
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Behind what says whether rays take either (rt_scene's), before the occlusion's own.
  twattila::light_bounce::Share(shader_injection.ssao_mode >= 1.f && shader_injection.rt_ambient_alone == 0.f && shader_injection.ssao_sky == 0.f,
                                {.resolution = shader_injection.ssao_resolution,
                                 .strength = shader_injection.ssao_strength,
                                 .radius = shader_injection.ssao_radius,
                                 .thickness = shader_injection.ssao_thickness,
                                 .quality = shader_injection.ssao_quality,
                                 .directions = shader_injection.ssao_directions,
                                 .auto_thickness = shader_injection.ssao_auto_thickness,
                                 .temporal = shader_injection.ssao_temporal,
                                 .denoise = shader_injection.ssao_denoise});
#endif
  shader_injection.ssao_scale = twattila::ao_pass::ResolutionScale(shader_injection.ssao_resolution);
  shader_injection.ssao_frame =
      twattila::ao_pass::Update(shader_injection.ssao_mode >= 1.f && shader_injection.rt_ambient_alone == 0.f,
                                shader_injection.ssao_temporal != 0.f,
                                shader_injection.ssao_scale, shader_injection.ssao_denoise != 0.f,
                                shader_injection.ssao_sky != 0.f,
                                shader_injection.rt_ambient_alone != 0.f && !rt_settings.path_ambient);
  twattila::ao_at_sun::Update(shader_injection.ssao_mode >= 1.f && shader_injection.rt_ambient_alone == 0.f);
  if constexpr (ATTILA64) {
    // The game's ELF image, mapped by the loader's game thread before the first frame (the probe and test devices never
    // present): its build id and code ranges for the map trace's callers, read inside its first page only.
    if (!identity_read.exchange(true)) {
      constexpr uintptr_t GAME_BASE = 0x400000;
      constexpr size_t PAGE = 4096;
      constexpr DWORD READABLE = PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE;
      MEMORY_BASIC_INFORMATION region = {};
      const bool readable = VirtualQuery(reinterpret_cast<const void*>(GAME_BASE), &region, sizeof(region)) == sizeof(region)
                            && region.State == MEM_COMMIT && (region.Protect & READABLE) != 0 && (region.Protect & PAGE_GUARD) == 0
                            && region.RegionSize >= PAGE;
      const auto* page = reinterpret_cast<const uint8_t*>(GAME_BASE);
      // Elf64_Phdr.
      struct ProgramHeader {
        uint32_t type;
        uint32_t flags;
        uint64_t offset;
        uint64_t address;
        uint64_t physical_address;
        uint64_t file_size;
        uint64_t memory_size;
        uint64_t align;
      };
      std::string build_id = "none";
      std::vector<std::pair<uintptr_t, uintptr_t>> ranges;
      // ELF magic, 64-bit, little endian; the program header table (e_phoff, e_phentsize, e_phnum) inside the page.
      bool elf = readable && std::memcmp(page, "\x7F" "ELF\x02\x01", 6) == 0;
      uint64_t table = 0;
      uint16_t entry_size = 0;
      uint16_t entries = 0;
      if (elf) {
        std::memcpy(&table, page + 32, sizeof(table));
        std::memcpy(&entry_size, page + 54, sizeof(entry_size));
        std::memcpy(&entries, page + 56, sizeof(entries));
        elf = entry_size == sizeof(ProgramHeader) && table <= PAGE && entries <= (PAGE - table) / sizeof(ProgramHeader);
      }
      for (uint16_t index = 0; elf && index < entries; ++index) {
        ProgramHeader header;
        std::memcpy(&header, page + table + (index * sizeof(header)), sizeof(header));
        // PT_LOAD with PF_X: game code.
        if (header.type == 1 && (header.flags & 1u) != 0 && header.memory_size <= UINTPTR_MAX - header.address) {
          ranges.emplace_back(header.address, header.address + header.memory_size);
        }
        // PT_NOTE inside the page: its notes (name size, description size, type, then the 4-aligned name and description).
        if (header.type != 4 || header.offset > PAGE || header.file_size > PAGE - header.offset) continue;
        const uint64_t notes_end = header.offset + header.file_size;
        for (uint64_t at = header.offset; at + 12 <= notes_end;) {
          std::array<uint32_t, 3> note;
          std::memcpy(note.data(), page + at, sizeof(note));
          const uint64_t name_at = at + 12;
          const uint64_t description_at = name_at + ((note[0] + 3ull) & ~3ull);
          const uint64_t next = description_at + ((note[1] + 3ull) & ~3ull);
          if (next > notes_end) break;
          // NT_GNU_BUILD_ID, owner "GNU".
          if (note[2] == 3 && note[0] == 4 && std::memcmp(page + name_at, "GNU", 4) == 0) {
            build_id.clear();
            for (const uint8_t byte : std::span(page + description_at, note[1])) {
              build_id += std::format("{:02x}", byte);
            }
          }
          at = next;
        }
      }
      // Each code range cut at its first page that is not committed and readable: the map trace's caller scan reads the
      // code bytes before a return address.
      for (auto& [begin, end] : ranges) {
        uintptr_t at = begin;
        MEMORY_BASIC_INFORMATION code = {};
        while (at < end && VirtualQuery(reinterpret_cast<const void*>(at), &code, sizeof(code)) == sizeof(code)
               && code.State == MEM_COMMIT && (code.Protect & READABLE) != 0 && (code.Protect & PAGE_GUARD) == 0) {
          at = reinterpret_cast<uintptr_t>(code.BaseAddress) + code.RegionSize;
        }
        end = std::min(end, at);
      }
      std::erase_if(ranges, [](const std::pair<uintptr_t, uintptr_t>& range) { return range.second <= range.first; });
      if (elf && !ranges.empty()) {
        renodx::utils::log::i("[Total War] 64-bit Attila: game code mapped, build id ", build_id, ", ", ranges.size(), " code ranges");
        // Its offsets are the game's addresses (base 0).
        twattila::frame_trace::SetGameCode("game_code_64bit", 0, std::move(ranges));
      } else {
        renodx::utils::log::w("[Total War] 64-bit Attila: game code not readable at the first present");
      }
      // The start files as this start has them (the loader writes them from the start window's ticks before the add-on
      // loads; their owners read them only at the start). No exe path: none is read.
      if (const std::filesystem::path exe_dir = renodx::utils::path::GetExecutableBasePath(); !exe_dir.empty()) {
        const bool fix_loaded = GetModuleHandleW(L"perffix64.dll") != nullptr;
        std::error_code error;
        // Engine Performance Fix (perffix64.dll, started by the loader before the game's code): its FrameBridge
        // upscaling and its waving flags.
        if (fix_loaded) {
          // <game>\FrameBridge\helper64.exe and its settings.txt not saying off (S28 picker.c:236-263).
          const std::filesystem::path framebridge = exe_dir.parent_path() / L"FrameBridge";
          framebridge_on = std::filesystem::exists(framebridge / L"helper64.exe", error)
                           && !twattila::start_files::FrameBridgeOff(framebridge / L"settings.txt");
          // PerfFix's own line for them installed (7.7.1: "flag wave on: <pack> carries flagwave\flag_wave.txt = 1";
          // earlier: "flag wave: on ("; its other flag wave lines say why not), and no flagwave_off.txt from the start
          // window's tick (S28 plugins.inc:200-211).
          bool flags_installed = false;
          twattila::start_files::ForEachLine(exe_dir / L"perffix64.log", [&flags_installed](std::string_view line) {
            flags_installed = flags_installed || line.find(" flag wave on: ") != std::string_view::npos
                              || line.find(" flag wave: on (") != std::string_view::npos;
          });
          waving_flags_on = flags_installed && !std::filesystem::exists(exe_dir / L"flagwave_off.txt", error);
          renodx::utils::log::i(std::format("[Total War] 64-bit Attila: Engine Performance Fix loaded: FrameBridge upscaling {}, waving flags {}",
                                            (framebridge_on ? "on" : "off"), (waving_flags_on ? "on" : "off")));
        }
        // The CPU page's rows as this start read them: the fix's section while it is loaded or its DLL is there (Sol's
        // perffix_available, S28 picker.c:214-229: plugins\perffix64.dll or the Workshop copy, which the loader copies
        // in at the next start); the loader is the exe (its file version gates Task Waits).
        const bool fix_installed =
            fix_loaded || std::filesystem::exists(exe_dir / L"plugins\\perffix64.dll", error)
            || std::filesystem::exists(
                exe_dir / L"..\\..\\..\\workshop\\content\\325610\\3824249154\\perffix64.dll", error);
        const std::optional<std::array<uint16_t, 4>> loader_version = twattila::ModuleFileVersion(nullptr);
        // Read before the lock: the page draws under it.
        StartFileRows applied = {
            .exe_dir = exe_dir,
            .loader_version = loader_version,
            .fix_installed = fix_installed,
            .settings_applied = twattila::start_files::StartWindowRows(exe_dir, loader_version, fix_installed,
                                                                       twattila::dlaa_bridge::HelperInstalled()),
            .fix_applied = twattila::start_files::FixRows(exe_dir / L"heapfix.ini"),
        };
        // FrameBridge upscaling reading On beside this mod's helper (ATN 12-16: "Just turn it off. Ours is better."):
        // its Off written once, the CPU page's write, before the page has rows (none of its writes beside it). Sol's
        // loader reads it at the next start; his start window can still turn it on again.
        if (const auto upscaling =
                std::ranges::find_if(applied.settings_applied, &twattila::start_files::FileRow::off_only);
            upscaling != applied.settings_applied.end() && !framebridge_off_next_start) {
          twattila::start_files::FileRow off = *upscaling;
          off.value = 0;
          if (twattila::start_files::Write(exe_dir / L"settings.txt", twattila::start_files::FileKind::SETTINGS_TXT, off)
              != twattila::start_files::WriteResult::FAILED) {
            framebridge_off_next_start = true;
            renodx::utils::log::i("[Total War] 64-bit Attila: FrameBridge upscaling set to Off in settings.txt from the next start (it clashes with this mod's DLSS)");
          } else {
            renodx::utils::log::w("[Total War] 64-bit Attila: could not set FrameBridge upscaling to Off in settings.txt (in use or read-only)");
          }
        }
        const std::unique_lock lock(start_files_state.mutex);
        start_files_state.rows = std::move(applied);
      }
    }
    // The plugin's lookup, final here when init_device did not find it READY. Present runs on the loader's drawing
    // thread between frames (never Install from a bind or draw callback).
    if (twattila::attila64_plugin_link::Result() == twattila::attila64_plugin_link::Found::PENDING) {
      twattila::attila64_plugin_link::Lookup(true);
    }
    if (twattila::attila64_plugin_link::Result() == twattila::attila64_plugin_link::Found::READY) {
      namespace plugin = twattila::attila64_plugin;
      // The engine values the plugin checked: found once, then the sliders applied as on 32-bit (found: no module
      // lookup, no status line), then the restart-only ones and Loader Frame Cap mirrored for the next start.
      if (!graphics_found) {
        graphics_found = twattila::attila64_plugin_link::FindTweaks(graphics_options);
        // Campaign Tree Detail is one row of a value and a hook: without its hook (refused, switched off, or changed at
        // the game's start) its value stays the game's too. The rows offered are final once the values are (the
        // plugin's rows_changed is stored before its values' release).
        if (graphics_found && !GameCodeRowShown(PluginRow::CAMPAIGN_TREES)) {
          for (tw::engine_tweaks::Tweak& tweak : campaign_trees.tweaks) {
            tweak.value = nullptr;
          }
        }
        // As Update after its own Find: the game's own values an earlier image of the add-on kept (Uninstall).
        if (graphics_found) {
          tw::engine_tweaks::internal::Restore(graphics_options);
        }
      }
      // Soldiers Out of View: how far around the view, from the rays' room in the frame that ended (the campaign map has no
      // soldiers that ask).
      const bool soldiers_wanted = soldiers_out_of_view_row != 0.f && GameCodeRowShown(PluginRow::SOLDIERS_OUT_OF_VIEW)
                                   && twattila::frame_history::campaign_frames.load(std::memory_order_relaxed) == 0;
      const float soldier_reach = twattila::soldier_reach::Next(
          &soldier_reach_state,
          twattila::soldier_reach::METRES[std::clamp(static_cast<size_t>(std::max(soldiers_out_of_view_row, 0.f)), size_t{0},
                                                     twattila::soldier_reach::METRES.size() - 1)],
          (soldiers_wanted ? twattila::rt_scene::UnitRoom() : std::nullopt));
      if (graphics_found) {
        // The game's quick test drops who is far outside before it asks, and before all his other work: off only while the
        // reach is above 0 (none with the rays off or their room full), else the game's value. Through the player's own test
        // row, whose choice wins.
        const float player_culling = fast_soldier_culling->scale;
        if (soldier_reach > 0.f && player_culling == CULLING_GAME) {
          fast_soldier_culling->scale = CULLING_OFF;
        }
        tw::engine_tweaks::Update(L"empire.retail.dll", graphics_options, nullptr, &graphics_found, graphics_status);
        fast_soldier_culling->scale = player_culling;
      }
      twattila::attila64_plugin_link::MirrorRestartValues(loader_frame_cap_row != 0.f, static_cast<int>(shadow_map_size),
                                                          SteadyShadowMaps(rt_settings), engine_code_row != 0.f);
      // src: the 32-bit shadow_map::Set call below (the row on and the rays' shadows on).
      twattila::attila64_plugin_link::MirrorShadowCascades(TwoShadowCascades(rt_settings));
      // A hand-edited ReShade.ini may hold any choice: the nearest one of the table.
      const int animation_pages_choice =
          std::clamp(static_cast<int>(animation_pages_row), 0, static_cast<int>(ANIMATION_PAGE_COUNTS.size()) - 1);
      twattila::attila64_plugin_link::MirrorAnimationPages(ANIMATION_PAGE_COUNTS[animation_pages_choice]);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::SPRITE_SHADOW_BUILD,
                                                   sprite_shadow_build_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::PARALLEL_NODE_CLEARS,
                                                   parallel_node_clears_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::SOLDIER_PACK,
                                                   soldier_pack_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::PACK_DRAWN_ONLY,
                                                   pack_drawn_only_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::PICKING_LISTS,
                                                   picking_lists_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::LIST_WARM,
                                                   list_warm_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::SOLDIER_RUNS,
                                                   soldier_runs_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::EARLY_SOLDIER_SORT,
                                                   early_soldier_sort_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::SOUND_GUARD,
                                                   sound_guard_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::CONTACT_PREFETCH,
                                                   contact_prefetch_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::PARTICLE_ADD,
                                                   particle_add_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::EFFECT_TYPES,
                                                   effect_types_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(
          twattila::attila64_plugin_link::RestartSwitch::CACHED_PARTICLE_COUNT, particle_count_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::GAME_CODE_AVX2,
                                                   game_code_avx2_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::SOLDIERS_AHEAD,
                                                   soldiers_ahead_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::PART_COPY,
                                                   part_copy_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::POSE_MULTIPLY,
                                                   soldier_bones_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::LOS_LANES,
                                                   los_lanes_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::GAME_CODE_AVX512,
                                                   game_code_avx512_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::PERFFIX_BLOCKS,
                                                   perffix_blocks_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::FATIGUE_MEMO,
                                                   fatigue_memo_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::SOLDIER_POOL,
                                                   soldier_pool_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::SCENERY_POOL,
                                                   scenery_pool_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::VEGETATION_POOL,
                                                   vegetation_pool_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::DETAIL_POOL,
                                                   detail_pool_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::OBJECT_LIST_SORT,
                                                   object_list_sort_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::SQRT_IN_PLACE,
                                                   sqrt_in_place_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::HAS_ITEMS,
                                                   has_items_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::FLAG_AHEAD,
                                                   flag_ahead_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::UNIT_COPY,
                                                   unit_copy_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::FORMATION_SORT,
                                                   formation_sort_row != 0.f);
      twattila::attila64_plugin_link::MirrorSwitch(twattila::attila64_plugin_link::RestartSwitch::STEP_PIECES_FIRST,
                                                   step_pieces_row != 0.f);
      // The scale rows' hooks, folded as the 32-bit hooks fold them (graphics_hooks.hpp OnUnitDistances, its battle
      // budget 1 until Big Battle Fix; engine_code.hpp's 1 / Model Detail squared); the other scales neutral.
      std::array<float, plugin::SCALE_COUNT> scales = plugin::NEUTRAL_SCALES;
      for (size_t size = 0; size < unit_detail.size(); ++size) {
        scales[plugin::SCALE_UNIT_LOD + size] = unit_detail[size].scale;
      }
      std::fill_n(&scales[8], 4, unit_animation.scale);
      scales[12] = unit_variety.scale;
      scales[13] = facial_animation.scale;
      scales[14] = hand_animation.scale;
      scales[15] = footstep_effects.scale;
      scales[16] = (twattila::rt_scene::CastersSkipped() ? 0.f : 1.f);
      scales[plugin::SCALE_MODEL_DETAIL] = 1.f / (object_detail.scale * object_detail.scale);
      // Soldier Part Detail Distance (pkgb 4.4: the soldier parts' keys x 1 / it squared) only while it differs from
      // Model Detail Distance: at equal rows the slot stays neutral (the parts follow Model Detail, today's picture).
      if (soldier_parts.scale != object_detail.scale) {
        scales[plugin::SCALE_SOLDIER_PARTS] = 1.f / (soldier_parts.scale * soldier_parts.scale);
      }
      // Campaign Tree Detail's hook (graphics_hooks.hpp Update: the distances squared) only while its engine value is
      // found and kept too (above): its row shows with both, so nothing applies while the player cannot see it.
      if (OptionValuesFound(campaign_trees)) {
        scales[plugin::SCALE_CAMPAIGN_TREES] = campaign_trees.scale * campaign_trees.scale;
      }
      // The grass rows as graphics_hooks.hpp's scrub hooks take them: the models' LODs x Grass Detail squared, the
      // cells' radius and bias x it, the bias / Grass Density (at least its floor).
      scales[plugin::SCALE_GRASS_LOD] = grass_distance.scale * grass_distance.scale;
      scales[plugin::SCALE_GRASS_RADIUS] = grass_distance.scale;
      scales[plugin::SCALE_GRASS_DENSITY] =
          std::max(grass_density.scale, twattila::graphics_hooks::GRASS_DENSITY_FLOOR);
      // Building Model Detail Distance (pkgb 4.3 M03: the other callers' LODs x it squared) only while it differs from
      // Grass Detail Distance: at equal rows the slot stays neutral (it follows the grass scale, today's picture), as
      // pkgb 4.4 publishes the soldier-part row.
      if (building_models.scale != grass_distance.scale) {
        scales[plugin::SCALE_OBJECT_LOD] = building_models.scale * building_models.scale;
      }
      if (lod_caller_trace_asked.exchange(false, std::memory_order_relaxed)) {
        scales[plugin::SCALE_CALLER_TRACE] = 1.f;
      }
      // The sprite rows as graphics_hooks.hpp's Update takes them: the main view's focal length / Sprite Size while Small
      // Soldiers as Sprites is on and Sprite Size above 0 (0: off, also with no main camera yet), the dead soldiers'
      // distance x Dead Unit Detail.
      scales[plugin::SCALE_SPRITE_DISTANCE] =
          ((small_soldiers_as_sprites != 0.f && sprite_size > 0.f)
               ? twattila::anti_aliasing::MainFocalPixels() / sprite_size
               : 0.f);
      scales[plugin::SCALE_DEAD_UNITS] = dead_units.scale;
      scales[plugin::SCALE_SOLDIER_REACH] = soldier_reach;
      // Keep Buildings, Trees and Ground Out of View: the ground's half, in battles.
      scales[plugin::SCALE_GROUND_TILES] =
          ((twattila::frame_history::campaign_frames.load(std::memory_order_relaxed) == 0 && twattila::rt_scene::KeepsGround()) ? 1.f : 0.f);
      twattila::attila64_plugin_link::PublishScales(scales);
      // shadow_pass's Update runs every present (it ends the frame's counts), here its second site: the 32-bit one
      // below waits for the at-start tests; the port has none.
      const bool pass_draw =
          twattila::shadow_pass::Update(shadow_pass_row != 0.f, twattila::rt_scene::CastersSkipped(), true);
      // Bone flush: before each bone pack, limb motion vectors' unit records (object_motion's own switch:
      // FlushUnitRecords has work only while it is on) and Batched Unit Capture's corners while the batch is wanted
      // (Update keeps the rows the plugin offers; the draws batch only once the flush runs on the draw thread:
      // UnitFlushRunsHere, AttachAddon's host line).
      twattila::attila64_plugin_link::Update(
          ((twattila::object_motion::Active()
            || twattila::rt_scene::UnitBatchWanted(rt_settings))
               ? plugin::RowBit(plugin::ROW_BONE_FLUSH)
               : 0u)
          | (pass_draw ? plugin::RowBit(plugin::ROW_PASS_DRAW) : 0u)
          // E-ID0's windows (rt_scene.hpp LightIdLog): the light identity's rows.
          | (twattila::rt_scene::LightIdWanted() ? plugin::RowBit(plugin::ROW_LIGHT_ID) : 0u)
          | (twattila::soldier_host::WantsKeys() ? plugin::RowBit(plugin::ROW_SOLDIER_ID) : 0u),
          keep_battle_core_row != 0.f,
          // Hidden until measured: the plugin's own bit stays (a saved On, from a copied 32-bit ini say, waits too).
          (RENDER_CORE_ROW_MEASURED ? keep_render_core_row != 0.f : twattila::attila64_plugin_link::RENDER_CORE_DEFAULT),
          static_cast<uint32_t>(effects_on_all_cores_row),
          // Hidden until measured: the plugin's default bit is written (a hand-edited Off waits too).
          (BATTLE_STEP_ROW_MEASURED ? faster_battle_step_row != 0.f
                                    : twattila::attila64_plugin_link::BATTLE_STEP_DEFAULT),
          // Hidden until measured: no CORE_SPLIT write, so the plugin's ContactSplit key holds (a saved On waits too).
          (CONTACT_SPLIT_ROW_MEASURED ? std::optional<bool>(multithreaded_collisions_row != 0.f) : std::nullopt),
          // Greyed out until measured: no CORE_HAND_OVER_POINT write, so the plugin's HandOver key holds.
          (twattila::attila64_plugin_link::HAND_OVER_ROW_MEASURED ? std::optional<bool>(battle_hand_over_row != 0.f)
                                                                   : std::nullopt),
          SteadyShadowMaps(rt_settings));
    }
    // Everything below writes the 32-bit game's code or values.
    return;
  }
  // After the at-start tests' thread (one writer at a time).
  if (!at_start_done.load()) return;
  // Too few CPUs for the game leave no room for workers: every pool user's stage that wakes workers is off (the game's own
  // code runs, as with the rows off), and the pool stops.
  const bool pool_room = (twattila::worker_pool::BudgetWorkers(game_cpus) != 0);
  const bool effect_update_on = (pool_room && effect_update_row != 0.f);
  uint32_t recording_groups = 0;
  // Any user of the worker pool is in a stage that wakes workers.
  bool pool_in_use = effect_update_on;
  bool instance_fill_on = false;
  bool fill_fold_on = false;
#if defined(TWATTILA_DRAW_RECORDING)
  twattila::draw_recording::Settings recording = {
      .stage = static_cast<twattila::draw_recording::Stage>(draw_recording_stage_row),
      .loops = 0,
      // The thread context_hooks installed on (0: not installed), for the trace's note.
      .context_hooks_thread = twattila::context_hooks::HookedThread(),
      .b_families = static_cast<uint32_t>(draw_recording_families_row)};
  for (size_t group = 0; group < draw_recording_group_rows.size(); ++group) {
    recording.loops |= (draw_recording_group_rows[group] != 0.f ? 1u << group : 0u);
  }
  const bool recording_wakes_workers = (recording.stage == twattila::draw_recording::Stage::TOUCH_AHEAD
                                        || recording.stage == twattila::draw_recording::Stage::ONE_WORKER
                                        || recording.stage == twattila::draw_recording::Stage::WORKERS);
  // Before SiteGroups: no room takes the sites out (the stages that need no worker stay as set).
  if (recording_wakes_workers && !pool_room) {
    recording.stage = twattila::draw_recording::Stage::OFF;
  }
  recording_groups = twattila::draw_recording::SiteGroups(recording.stage, recording.loops);
  pool_in_use |= (recording_wakes_workers && pool_room);
  instance_fill_on = (pool_room && instance_fill_row != 0.f);
  fill_fold_on = (pool_room && fill_fold_row != 0.f);
  pool_in_use |= instance_fill_on;
  // A fold still open here (a path that did not close it) would make the pool's Update wait for workers parked on its publish.
  twattila::draw_recording::CloseFoldAtPresent();
#endif
  const uint32_t env_generation = worker_env_generation.load(std::memory_order_relaxed);
  if (env_generation != worker_env_read_generation) {
    worker_env_read_generation = env_generation;
    particle_count_check_env = (GetEnvironmentVariableA("RENODX_TW_COUNT_CHECK", nullptr, 0) != 0);
    animation_check_env = (GetEnvironmentVariableA("RENODX_TW_ANIMATION_CHECK", nullptr, 0) != 0);
  }
  const twattila::animation_rows::Stage animation_stage =
      ((animation_rows_row == 0.f || !pool_room)
           ? twattila::animation_rows::Stage::OFF
           : (animation_check_env ? twattila::animation_rows::Stage::CHECK : twattila::animation_rows::Stage::ON));
  pool_in_use |= (animation_stage != twattila::animation_rows::Stage::OFF);
  // Before the users' own Updates.
  twattila::worker_pool::Update({.threads = static_cast<uint32_t>(worker_threads_row),
                                 .in_use = pool_in_use,
                                 .env_generation = env_generation,
                                 .game_cpus = game_cpus});
  // Before the engine code's: its site goes out after the stage is off, and goes in after the stage is on.
  twattila::animation_rows::Update(animation_stage, env_generation);
  twattila::engine_code::Update(engine_code_row != 0.f, twattila::engine_code::Game::ATTILA, render_lists_row != 0.f,
                                job_wakeups_row != 0.f, effect_prefetch_row != 0.f, emitter_prefetch_row != 0.f,
                                particle_prefetch_row != 0.f, sweep_prefetch_row != 0.f, object_detail.scale, recording_groups,
                                {.animation = animation_stage,
                                 .pending_sweep_trace = worker_trace_env,
                                 .effect_update = effect_update_on,
                                 .particle_count = (particle_count_row != 0.f),
                                 .particle_count_check = particle_count_check_env,
                                 .instance_fill = instance_fill_on,
                                 .fill_fold = fill_fold_on,
                                 .exit_job_drain = exit_job_drain_on});
  // After the engine code's Update (the sites are in or out for this present) and the pool's.
  twattila::effect_update::Update(effect_update_on, effect_spawns_row != 0.f, env_generation);
#if defined(TWATTILA_DRAW_RECORDING)
  // After the engine code's Update: the sites are in or out for this present, and only the groups whose sites all are
  // in run.
  recording.groups_in = twattila::engine_code::DrawRecordingGroupsIn();
  twattila::draw_recording::Update(recording);
#endif
  tw::engine_tweaks::Update(L"empire.retail.dll", graphics_options, twattila::engine_code::ModelDetailStatus(object_detail.scale), &graphics_found,
                            graphics_status);
  if (!shadow_size_locked) twattila::graphics_hooks::shadow_map::Set(std::exp2(shadow_map_size), TwoShadowCascades(rt_settings));
  twattila::graphics_hooks::Update(
      {
          .unit_detail = {unit_detail[0].scale, unit_detail[1].scale, unit_detail[2].scale, unit_detail[3].scale},
          .dead_units = dead_units.scale,
          .unit_animation = unit_animation.scale,
          .facial_animation = facial_animation.scale,
          .hand_animation = hand_animation.scale,
          .unit_variety = unit_variety.scale,
          .footstep_effects = footstep_effects.scale,
          .campaign_trees = campaign_trees.scale,
          .grass_distance = grass_distance.scale,
          .grass_density = grass_density.scale,
          // Under the rays' shadows the sun's shadow map draws nothing: the game drops the 3D shadows its unit shadow
          // distance rule lets go, as long as its casters are skipped (the game's own back at once when they aren't).
          .unit_shadows = (twattila::rt_scene::CastersSkipped() ? 0.f : 1.f),
          .big_battle_fix = big_battle_fix != 0.f,
          .sprite_pixels = (small_soldiers_as_sprites != 0.f ? sprite_size : 0.f),
          .focal_pixels = twattila::anti_aliasing::MainFocalPixels(),
      },
      &graphics_hooks_installed, graphics_status);
  twattila::shadow_pass::Update(shadow_pass_row != 0.f, twattila::rt_scene::CastersSkipped());
}

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX";
extern "C" __declspec(dllexport) constexpr const char* DESCRIPTION = "RenoDX - Total War: Attila by ATN";

namespace {

void ConfigureAddon() {
  if (configured) return;

  // Construct the non-trivial containers here rather than during DLL loading.
  BuildRuntimeData();

  // Shaders cb
  renodx::mods::shader::expected_constant_buffer_space = 50;
  renodx::mods::shader::expected_constant_buffer_index = 13;

  // Swapchain cb
  renodx::mods::swapchain::expected_constant_buffer_index = 13;
  renodx::mods::swapchain::expected_constant_buffer_space = 50;

  // Swapchain upgrade settings
  renodx::mods::swapchain::use_resource_cloning = true;
  // GetResourceViewClone answers the views never cloned without the view map's lock (resource.hpp ViewFilterData).
  renodx::utils::resource::use_view_filter = true;
  // Erase destroyed utils::resource entries + their sizing line (R-430 F7), the 64-bit add-on only (32-bit Attila is
  // frozen).
  renodx::utils::resource::use_resource_erase = ATTILA64;
  // A bind reuses its pipeline lookup's outcome until a pipeline write (pipeline.hpp BindCacheData): no map lock a bind.
  renodx::utils::pipeline::use_bind_cache = true;
  renodx::mods::swapchain::force_borderless = false;
  renodx::mods::swapchain::prevent_full_screen = true;
  // No Flush between the output pass and Present: D3D11's Present submits what is recorded, and whoever waits on a fence
  // flushes itself (dlaa_bridge.hpp). The 32-bit add-on is frozen.
  renodx::mods::swapchain::swapchain_proxy_auto_device_flush = !ATTILA64;

  // Proxy Shaders
  renodx::mods::swapchain::swap_chain_proxy_shaders = {
      {
          reshade::api::device_api::d3d11,
          {
              .vertex_shader = __swap_chain_proxy_vertex_shader_dx11,
              .pixel_shader = __swap_chain_proxy_pixel_shader_dx11,
          },
      },
  };

  // Resource Upgrades
#if RENODX_MODS_SWAPCHAIN_VERSION == 2
  renodx::mods::swapchain::resource_upgrade_infos.push_back({
#else
  renodx::mods::swapchain::swap_chain_upgrade_targets.push_back({
#endif
      .old_format = reshade::api::format::r8g8b8a8_unorm,
      .new_format = reshade::api::format::r16g16b16a16_float,
      .ignore_size = false,
      .use_resource_view_cloning = true,  // TODO: needed?
      .use_resource_view_hot_swap = true,
      .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER,
      .usage_include = reshade::api::resource_usage::render_target,
  });
#if defined(RENODX_TW_TRACED_GI_FORM)
  // The light buffer's RGBA16F twin the Light Bounce writes and, with the game's MSAA, the picture it is resolved into, which need not be a
  // render target (light_bounce.hpp SwitchTwin and OnResolveLight, the two places that turn a clone of this rule on).
  renodx::mods::swapchain::resource_upgrade_infos.push_back({
      .old_format = reshade::api::format::r11g11b10_float,
      .new_format = reshade::api::format::r16g16b16a16_float,
      .ignore_size = false,
      .use_resource_view_cloning = true,
      .use_resource_view_hot_swap = true,
      .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER,
      .usage_set = static_cast<uint32_t>(reshade::api::resource_usage::unordered_access),
      .usage_include = reshade::api::resource_usage::render_target | reshade::api::resource_usage::resolve_dest,
  });
#endif

  // Appended Settings (Graphics (Experimental))
  building_detail.tweaks = {
      // Battle buildings' LOD distances (100, 200, 300, 600 m; x their size / 20 with
      // battle_building_enable_lod_size_scale), copied into a building model's LODs when it loads (+0x17fc1c1).
      {.name = "battle_building_lod0_distance"},
      {.name = "battle_building_lod1_distance"},
      {.name = "battle_building_lod2_distance"},
      {.name = "battle_building_lod3_distance"},
  };
  // Campaign trees: the tree LOD hook (graphics_hooks.hpp, live) and the rigid tree LOD distance (100 m, read as 1 /
  // it, live). Plants (model type 0x6f) take these LOD distances when their models load (the model setup +0x17fbd00):
  // 60 m. Props: 60 m x 0.25-1 by quality, live.
  campaign_trees.tweaks = {{.name = "rigid_campaign_tree_lod"}};
  campaign_plants.tweaks = {
      {.name = "campaign_grass_lod0_distance"},
      {.name = "campaign_grass_lod1_distance"},
      {.name = "campaign_grass_lod2_distance"},
      {.name = "campaign_grass_lod3_distance"},
      {.name = "campaign_grass_lod4_distance"},
  };
  campaign_props.tweaks = {{.name = "campaign_props_max_distance"}};

  // Graphics 2 of 2's tests (twattila/engine_tests.hpp). The port: their values through the 64-bit engine plugin
  // (attila64_plugin_link::FindTweaks), the audio memory ones written at the next start (its restart mirror).
  engine_tests = twattila::engine_tests::Attila();
  if constexpr (ATTILA64) {
    // The port's tooltips where the shared ones do not hold: the 64-bit game has the room, and its own values are other ones.
    const auto tooltip_of = [](const char* key) -> std::string& {
      return std::ranges::find(engine_tests, key, &twattila::engine_tests::EngineTest::key)->tooltip;
    };
    tooltip_of("AudioSoundFileMemory") = "Memory for the loaded sound files. Restart the game. Game: 86 MB.";
    tooltip_of("GraphicsSoftGrassDistance") = "Grass is drawn soft (blended) up to here, cut out beyond (thin blades vanish).\n"
                                              "Heavier. Game: 25 or 15 m.";
    tooltip_of("GraphicsSoftLeavesDistance") = "Tree leaves are drawn soft (blended) up to here, cut out beyond. Heavier. Game: 25 or 35 m.";
    tooltip_of("GraphicsBigBuildingDetail") += " Only with Building Detail by Size on.";
    tooltip_of("GraphicsFastSoldierCulling") += " On: Soldiers Out of View can't work.";
    // What Game's is for each switch: the default of this game build, but for a value the game sets itself or does not have.
    for (auto& test : engine_tests) {
      if (!test.option.tweaks.front().three_way) continue;
      for (const auto& entry : twattila::attila64_plugin::TWEAKS) {
        if (entry.name != test.option.tweaks.front().name || entry.game_writes || entry.object == 0) continue;
        test.tooltip += (entry.default_bits != 0 ? " Game: On." : " Game: Off.");
      }
    }
  }
  fast_soldier_culling =
      &std::ranges::find(engine_tests, "GraphicsFastSoldierCulling", &twattila::engine_tests::EngineTest::key)->option;
  // Model Detail has no value on the port (its scale goes to the plugin's hook): it only adds the TweaksFound gate to its
  // row.
  graphics_options = {&object_detail, &building_detail, &campaign_trees, &campaign_plants, &campaign_props};
  for (auto& test : engine_tests) {
    graphics_options.push_back(&test.option);
  }
  talesofarise::pixel_trace::file_prefix = "attila";
  graphics_status = tw::engine_tweaks::StatusLine();
  reshade::get_config_value(nullptr, "Attila", "DisableGraphics", shadow_size_locked);
  reshade::get_config_value(nullptr, "Attila", "RaysShadowTheSun", rays_shadow_the_sun);
#if defined(TWATTILA_ENGINE_PROBE)
  // The probe build (engine_probe.hpp): the histograms go to the log this many presents after the first site was written (ReShade.ini [Total War] EngineProbePresents; none: never).
  if (int presents = 0; reshade::get_config_value(nullptr, "Total War", "EngineProbePresents", presents) && presents > 0) {
    twattila::engine_code::ProbeArm(static_cast<uint32_t>(presents));
  }
#endif
  ui_mod_compatibility = shadow_size_locked ? 1 : 0;
  // Every Graphics (Experimental) setting at its default: the presets change some, the rest goes back (none left over).
  // Not the ambient occlusion, the Light Bounce or the reflections (Graphics 1 of 2's: its own buttons reset them); the
  // tests too.
  std::vector<std::pair<std::string, float>> graphics_defaults = {
      {"GraphicsUnitDetailSmall", 1.f},
      {"GraphicsUnitDetailMedium", 1.f},
      {"GraphicsUnitDetailLarge", 1.f},
      {"GraphicsUnitDetailHuge", 1.f},
      {"GraphicsDeadUnits", 1.f},
      {"GraphicsUnitAnimation", 1.f},
      {"GraphicsFacialAnimation", 1.f},
      {"GraphicsHandAnimation", 1.f},
      {"GraphicsUnitVariety", 1.f},
      {"GraphicsFootstepEffects", 1.f},
      {"GraphicsBigBattleFix", 0.f},
      {"GraphicsAnimationPages", 0.f},
      {"GraphicsSmallSoldiersAsSprites", 0.f},
      {"GraphicsSpriteSize", 20.f},
      {"GraphicsShadowMapSize", 0.f},
      {"GraphicsObjectDetail", 1.f},
      {"GraphicsSoldierPartDetail", 1.f},
      {"GraphicsBuildingDetail", 1.f},
      {"GraphicsCampaignDetail", 1.f},
      {"GraphicsGrassDistance", 1.f},
      {"GraphicsGrassDensity", 1.f},
      {"GraphicsBuildingModelDetail", 1.f},
      {"GrassHeightDistance", 1.f},
      {"GraphicsCampaignPlants", 1.f},
      {"GraphicsCampaignProps", 1.f},
  };
  if constexpr (ATTILA64) {
    graphics_defaults.emplace_back("GraphicsSteadyShadowMaps", STEADY_SHADOW_MAPS_DEFAULT);
  }
  for (const auto& test : engine_tests) {
    // Its option's start: 1x, Game's (0), the game's value or the second choice (1).
    graphics_defaults.emplace_back(test.key, test.option.scale);
  }
  // A setting's row on the port: by GAME_CODE_ROWS' key or group, else TWEAKS by the value option it is bound to (the
  // tests); none for a setting the game's code does not read (shown as on 32-bit).
  const auto port_row_of = [](const renodx::utils::settings::Setting& setting) -> std::optional<PortRow> {
    const auto entry = std::ranges::find_if(GAME_CODE_ROWS, [&setting](const GameCodeRow& row) {
      return (!setting.key.empty() && setting.key == row.match) || (!setting.group.empty() && setting.group == row.match);
    });
    const auto bound = std::ranges::find_if(graphics_options, [&setting](const tw::engine_tweaks::Option* option) {
      return setting.binding == &option->scale;
    });
    const tw::engine_tweaks::Option* option = (bound != graphics_options.end() ? *bound : nullptr);
    if (entry != GAME_CODE_ROWS.end()) return PortRow{.row = entry->plugin_row, .option = option};
    if (option != nullptr) return PortRow{.row = PluginRow::TWEAKS, .option = option};
    return std::nullopt;
  };
  // A preset button: `defaults` with `changes` (in order) written to the settings. The port: only the rows shown (a
  // hidden row keeps its saved value).
  const auto preset = [port_row_of](const std::vector<std::pair<std::string, float>>& defaults,
                                    const std::vector<std::pair<std::string, float>>& changes) {
    return [defaults, changes, port_row_of] {
      auto values = defaults;
      for (const auto& [key, value] : changes) {
        std::ranges::find(values, key, &std::pair<std::string, float>::first)->second = value;
      }
      if constexpr (ATTILA64) {
        std::erase_if(values, [&port_row_of](const std::pair<std::string, float>& entry) {
          const auto* setting = renodx::utils::settings::FindSetting(entry.first);
          const std::optional<PortRow> port_row = (setting == nullptr ? std::nullopt : port_row_of(*setting));
          return port_row.has_value() && !port_row->Shown();
        });
      }
      renodx::utils::settings::UpdateSettings(values);
    };
  };
  // ATN's own settings: the CPU-heavy unit distances up, sprites nearer with 4x / 8x unit sizes (the Unit Sizes mod).
  const auto unit_detail_all = [](float scale) {
    return std::vector<std::pair<std::string, float>>{
        {"GraphicsUnitDetailSmall", scale},
        {"GraphicsUnitDetailMedium", scale},
        {"GraphicsUnitDetailLarge", scale},
        {"GraphicsUnitDetailHuge", scale},
    };
  };
  // Both of them.
  const std::vector<std::pair<std::string, float>> atn_settings = {
      {"GraphicsUnitVariety", 3.f},
      {"GraphicsFootstepEffects", 3.f},
      {"GraphicsCampaignDetail", 4.f},
      {"GraphicsCampaignPlants", 4.f},
      {"GraphicsCampaignProps", 4.f},
      {"GraphicsShadowMapSize", 2.f},
  };
  auto large_units = unit_detail_all(0.69f);
  large_units.insert(large_units.end(),
                     {{"GraphicsDeadUnits", 0.5f},
                      {"GraphicsUnitAnimation", 1.5f},
                      {"GraphicsFacialAnimation", 1.5f},
                      {"GraphicsHandAnimation", 1.5f},
                      {"GraphicsBuildingDetail", 3.f}});
  large_units.insert(large_units.end(), atn_settings.begin(), atn_settings.end());
  auto vanilla_units = unit_detail_all(1.2f);
  vanilla_units.insert(vanilla_units.end(),
                       {{"GraphicsDeadUnits", 0.85f},
                        {"GraphicsUnitAnimation", 3.f},
                        {"GraphicsFacialAnimation", 3.f},
                        {"GraphicsHandAnimation", 3.f},
                        {"GraphicsBuildingDetail", 4.f}});
  vanilla_units.insert(vanilla_units.end(), atn_settings.begin(), atn_settings.end());
  // The room for the animations stays the player's: both presets raise Unit Animation, which fills it.
  auto preset_defaults = graphics_defaults;
  std::erase_if(preset_defaults, [](const auto& entry) { return entry.first == "GraphicsAnimationPages"; });
  auto* note = tw::engine_tweaks::Note();
  note->label += " Some apply only after loading a battle or a save.";
  constexpr const char* PRESETS_TEXT = "The two presets below are the settings I would use myself.";
  if constexpr (!ATTILA64) {
    note->label = note->label + "\n" + PRESETS_TEXT;
  }
  const auto unit_distance = [](size_t index, const std::string& key, const std::string& label,
                                const std::string& units) {
    return tw::engine_tweaks::Slider(&unit_detail[index], key, label,
                                     "How far " + units + " stay 3D before turning into flat sprites.\n"
                                     "Higher: heavier for the CPU and GPU.",
                                     8.f, 0.1f);
  };
  // Two empty lines after this section (ATN).
  const auto empty_line = [] {
    return new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::TEXT,
        .label = "",
        .section = "Graphics (Experimental)",
    };
  };
  auto* ui_mod_row = new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
      .label = "UI 4K Mod Compatibility",  // the Graphics page takes it by this (graphics_page.hpp)
      .section = "Graphics (Experimental)",
      .on_draw = [] {
        const char* state = (ui_mod_compatibility != 0) ? "On" : "Off";
        if (ImGui::SliderInt("UI 4K Mod Compatibility", &ui_mod_compatibility, 0, 1, state,
                             ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput)) {
          reshade::set_config_value(nullptr, "Attila", "DisableGraphics", ui_mod_compatibility);
        }
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip("On (default): Shadow Map Size stays at the game's, for the UI 4K mod (it changes the\n"
                            "same game code). Everything else on this page works either way.\n"
                            "Takes effect after restarting the game. By hand: ReShade.ini, [Attila] DisableGraphics.");
        }
        ImGui::SameLine();
        const bool restart_pending = (ui_mod_compatibility != 0) != shadow_size_locked;
        ImGui::TextColored(ImVec4(1.f, 0.31f, 0.31f, 1.f), "%s",
                           (restart_pending ? RESTART_NOW : "Changing this needs a game restart."));
        return false;
      },
  };
  settings.insert(settings.end(), {
      note,
      ui_mod_row,
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "With my 4x / 8x unit sizes",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Unit Detail 0.69x, Dead Unit Detail 0.50x, Unit / Facial / Hand Animation 1.50x, Unit Variety and\n"
                     "Footstep Effects 3x, Building Detail 3x, Campaign Trees / Plants / Props 4x, Shadow Map Size 8192.\n"
                     "The rest at its default, but for Big Battle Animation Room: that stays as you set it.",
          .on_change = preset(preset_defaults, large_units),
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "With vanilla unit sizes",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Unit Detail 1.20x, Dead Unit Detail 0.85x, Unit / Facial / Hand Animation, Unit Variety and\n"
                     "Footstep Effects 3x, Building Detail 4x, Campaign Trees / Plants / Props 4x, Shadow Map Size 8192.\n"
                     "The rest at its default, but for Big Battle Animation Room: that stays as you set it.",
          .on_change = preset(preset_defaults, vanilla_units),
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "Reset",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = (ATTILA64 ? "Every setting of this page back to its default, and Shadow Map Size and Steady Shadow Maps on\n"
                                 "Graphics 1 of 2 too."
                               : "Every setting of this page back to its default, and Shadow Map Size on Graphics 1 of 2 too."),
          .on_change = preset(graphics_defaults, {}),
      },
  });
  // The port: the presets' sentence as its own row right after the note, shown with the buttons (they come with the
  // Unit Detail rows, which another row of the section can show without).
  if constexpr (ATTILA64) {
    settings.insert(std::next(std::ranges::find(settings, note)),
                    new renodx::utils::settings::Setting{
                        .value_type = renodx::utils::settings::SettingValueType::TEXT,
                        .label = PRESETS_TEXT,
                        .section = note->section,
                        .tint = note->tint,
                        .is_visible = [] { return GameCodeRowShown(PluginRow::UNIT_LOD); },
                    });
  }
  {
    const auto reflections = twattila::feature_settings::SsrSettings(&shader_injection, &ssr_denoiser, ATTILA64);
    settings.insert(settings.end(), reflections.begin(), reflections.end());
  }
  // Off until the maintainer has seen the picture pair (R-2522).
  if constexpr (ATTILA64) {
    settings.push_back(new renodx::utils::settings::Setting{
        .key = "RayTracedSmokeTorchLevel",
        .binding = &shader_injection.smoke_torch_level,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Stronger Torch Light on Smoke (Experimental)",
        .section = twattila::feature_settings::AA_SECTION,
        .tooltip = "Torches and fires light smoke and dust as strongly as in NVIDIA's RTX Remix: most smoke 11 times\n"
                   "more, the smoke of some fires a tenth less.\n"
                   "Needs Torch and Fire Light in Fog and Smoke above 0.",
        .labels = {"Off", "On"},
        .is_enabled = [] { return rt_sliders.light_glow > 0.f && rt_sliders.sun_shadows != 0.f && twattila::feature_settings::Upscaling(aa_sliders); },
    });
  }
  // Sharp Ray-Traced Reflections (Experimental, off: the game's look, also in Reset and every preset; ATN 2026-11-16):
  // ssr00 / ssr01 leave the reflections blur's roughness step at 0 where the rays reflect (test/tw_thrones_ssr part H).
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RayTracedSharpReflections",
      .binding = &shader_injection.rays_sharp_reflections,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 0.f,
      .label = "Sharp Ray-Traced Reflections (Experimental)",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "Ray-traced reflections without the game's blur on top of them: sharper.\n"
                 "Off: the game's look.",
      .is_visible = [] { return !ATTILA64 && rt_sliders.reflections != 0.f && twattila::feature_settings::Upscaling(aa_sliders); },
  });
  // Not in the shared list of rows: Warhammer III has this key already.
  if constexpr (ATTILA64) {
    settings.push_back(new renodx::utils::settings::Setting{
        .key = "RayTracedReflectionFog",
        .binding = &rt_sliders.reflection_fog,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Fog on Reflected and Bounced Light",
        .section = twattila::feature_settings::AA_SECTION,
        .tooltip = "The game's haze also lies over what water and armour reflect and over light that bounces.\n"
                   "With Sky Light at NVIDIA's also over the sky that lights the ground.\n"
                   "About 100 MB of video memory when only the bounced light is ray-traced; else nothing extra.",
        .labels = {"Off", "On"},
        .is_enabled = [] { return ((rt_sliders.reflections != 0.f || rt_sliders.light_bounce != 0.f) && twattila::feature_settings::Upscaling(aa_sliders)) || shader_injection.ssr_hierarchical != 0.f; },
    });
  }
#if !defined(RENODX_TW_TRACED_GI_FORM)
  // Path-Traced Reflection Occlusion (on, ATN 2026-11-16 "if it is more correct, add it as on default but an extra slider"):
  // Path-Traced Ambient's AO is white, the game's reflections had no occlusion; ssr00 / ssr01 take the specular occlusion
  // at this strength (0: none, as the game, and nothing traced for it; test/tw_thrones_ssr part I).
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "PathTracedReflectionOcclusion",
      .binding = &path_reflection_occlusion,
      .default_value = 1.f,
      .label = "Path-Traced Reflection Occlusion",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "Reflections darken where something blocks the sky: no bright sky in dark corners.\n"
                 "0: off.",
      .max = 1.f,
      .format = "%.2f",
      .is_visible = [] {
        return twattila::rt_scene::PathsBringSky(rt_sliders) && rt_sliders.specular_occlusion == 0.f
               && twattila::feature_settings::Upscaling(aa_sliders);
      },
  });
#endif
  settings.insert(settings.end(), {
      new renodx::utils::settings::Setting{
          .key = "ssr_quality",
          .binding = &shader_injection.ssr_quality,
          .default_value = 1.f,
          .label = "Reflection Quality",
          .section = "Graphics (Experimental)",
          .tooltip = "Screen-space reflections (water, armour, metal): more steps, so reflections reach farther\n"
                     "with fewer gaps. Heavier. Below 1x: faster, shorter. Needs in-game Screen Space Reflections on.",
          .min = 0.25f,
          .max = 16.f,
          .format = "%.2fx",
      },
      unit_distance(0, "GraphicsUnitDetailSmall", "Unit Detail: Foot Soldiers", "foot soldiers"),
      unit_distance(1, "GraphicsUnitDetailMedium", "Unit Detail: Cavalry", "cavalry"),
      unit_distance(2, "GraphicsUnitDetailLarge", "Unit Detail: Elephants", "elephants and other large units"),
      unit_distance(3, "GraphicsUnitDetailHuge", "Unit Detail: Artillery", "artillery and other huge units"),
      tw::engine_tweaks::Slider(&dead_units, "GraphicsDeadUnits", "Dead Unit Detail Distance",
                                "Where dead soldiers turn into flat sprites, x the living ones' distance.\n"
                                "Lower: cheaper battles with many dead.",
                                1.f, 0.05f),
      tw::engine_tweaks::Slider(&unit_animation, "GraphicsUnitAnimation", "Unit Animation Distance",
                                "How far standing and marching soldiers move on their own (beyond it they copy their\n"
                                "neighbours' moves). Most fighting and shooting soldiers always do, at any distance.\n"
                                "Higher: heavier for the CPU.",
                                4.f, 0.1f),
      tw::engine_tweaks::Slider(&facial_animation, "GraphicsFacialAnimation", "Facial Animation Distance",
                                "How far soldiers' faces move. Higher: heavier for the CPU. Game: 10 m.", 8.f, 0.1f),
      tw::engine_tweaks::Slider(&hand_animation, "GraphicsHandAnimation", "Hand Animation Distance",
                                "How far soldiers' hands and fingers move. Higher: heavier for the CPU. Game: 10 m.", 8.f,
                                0.1f),
      tw::engine_tweaks::Slider(&unit_variety, "GraphicsUnitVariety", "Unit Variety Distance",
                                "How far soldiers keep their own heads and gear (beyond it they look alike).\n"
                                "Higher: heavier.",
                                4.f, 0.1f),
      tw::engine_tweaks::Slider(&footstep_effects, "GraphicsFootstepEffects", "Footstep Effects Distance",
                                "How far soldiers' footsteps kick up dust. Higher: heavier.", 4.f, 0.1f),
      tw::engine_tweaks::Slider(&object_detail, "GraphicsObjectDetail", "Model Detail Distance",
                                "Battle: trees and other objects keep their detailed versions farther away. Higher: heavier.", 8.f),
      tw::engine_tweaks::Slider(&building_detail, "GraphicsBuildingDetail", "Building Detail Distance",
                                "Battle: buildings keep their detailed versions farther away. Higher: heavier for the\n"
                                "CPU, most of all in cities. From the next battle.",
                                8.f),
      tw::engine_tweaks::Slider(&campaign_trees, "GraphicsCampaignDetail", "Campaign Tree Detail Distance",
                                "Campaign map: trees keep their detail farther away. Higher: heavier.", 4.f),
      tw::engine_tweaks::Slider(&campaign_plants, "GraphicsCampaignPlants", "Campaign Plant Detail Distance",
                                "Campaign map: plants keep their detail farther away. Higher: heavier. From the next\n"
                                "campaign load.",
                                4.f),
      tw::engine_tweaks::Slider(&campaign_props, "GraphicsCampaignProps", "Campaign Prop Distance",
                                "Campaign map: props are drawn farther away. Higher: heavier.", 4.f),
      new renodx::utils::settings::Setting{
          .key = "GraphicsShadowMapSize",
          .binding = &shadow_map_size,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Shadow Map Size",
          .section = "Graphics (Experimental)",
          // The port: no lock (the plugin checks the game's bytes before it writes, so another mod's change refuses
          // the row).
          .tooltip = (ATTILA64 ? "Sharper sun shadows that flicker less, at every Shadows setting. More video memory. Applies\n"
                                 "after a restart. Automatic: 4096 with Steady Shadow Maps, else the game's 2048."
                               : "Sharper sun shadows that flicker less, at Shadows Max (lower Shadows settings scale\n"
                                 "with it). More video memory. Applies after a restart. Locked by UI 4K Mod Compatibility."),
          // The port: a saved 0, the default before Automatic, is Automatic now; a saved 4096 or 8192 stays.
          .labels = (ATTILA64 ? std::vector<std::string>{"Automatic", "4096", "8192", "2048 (Game's)"}
                              : std::vector<std::string>{"2048 (Game's)", "4096", "8192"}),
          .is_enabled = [] { return ATTILA64 || !shadow_size_locked; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedShadowCascades",
          .binding = &shadow_cascades_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Two Shadow Cascades Under Rays (Experimental)",
          .section = "Graphics (Experimental)",
          // deviation: the port's text drops "or a change of the game's Shadows option" and the lock, because the
          // plugin patches at its init only and checks the game's bytes itself (as Shadow Map Size above).
          .tooltip = std::string("With ray-traced shadows: the game prepares 2 shadow cascades, as at Shadows Medium, instead of 4.\n"
                                 "The rays shadow instead; faster in forests. ")
                     + (ATTILA64 ? "Applies after a restart.\nTurn the rays' shadows off later: restart again to get all 4 back."
                                 : "On, off and the rays' shadows off apply after a restart\n"
                                   "or a change of the game's Shadows option. Locked by UI 4K Mod Compatibility."),
          .labels = {"Off", "On"},
          .is_enabled = [] { return ATTILA64 || !shadow_size_locked; },
      },
      new renodx::utils::settings::Setting{
          .key = "FasterRenderLists",
          .binding = &render_lists_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Faster Render Lists",
          .section = "Graphics (Experimental)",
          .tooltip = "The game's draw lists stop rewriting a flag every CPU core reads for each item they take:\n"
                     "less waiting between the cores in big battles. Same results.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "FasterJobWakeUps",
          .binding = &job_wakeups_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Faster Job Wake-Ups (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "The game's main thread wakes its helper threads one by one; now one helper wakes the others.\n"
                     "Less CPU time on the main thread in big battles. Same results.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "FewerConstantUploads",
          .binding = &fewer_constant_uploads_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = (ATTILA64 ? 1.f : 0.f),
          .label = (ATTILA64 ? "Fewer Constant Uploads (restart)" : "Fewer Constant Uploads (Experimental)"),
          .section = "Graphics (Experimental)",
          .tooltip = "The mod's shader settings go to the GPU once a frame instead of before every draw:\n"
                     "less waiting on the graphics driver on the render thread. Same results.\n"
                     "Turning it off takes effect after restarting the game.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "FewerDriverWaits",
          .binding = &fewer_driver_waits_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Fewer Driver Waits (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "The game's shader constants go to the GPU through one shared ring instead of a new buffer each time:\n"
                     "the render thread waits less for the graphics driver. Same results.\n"
                     "Turning it off takes effect after restarting the game.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "FasterEffectPrefetch",
          .binding = &effect_prefetch_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Faster Effect Prefetch (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "The game's effect update asks the memory for the sub-effects and particles coming up next while it works on the current one.\n"
                     "May lower the CPU waiting in big battles. Same results.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "KeepRenderCoreFree",
          .binding = &keep_render_core_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = KEEP_RENDER_CORE_DEFAULT,
          .label = "Keep Render Core Free (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "Keeps the second half of the render thread's CPU core free for it.\n"
                     "Only the game's own threads move, inside the CPU cores Windows or your own rules give the game. Same results.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "FasterEmitterPrefetch",
          .binding = &emitter_prefetch_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Faster Emitter Prefetch (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "The game's effect update asks the memory for the emitters coming up next, and for what they read first, while it\n"
                     "works on the current one. May lower the CPU waiting in big battles. Same results.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "FasterParticlePrefetch",
          .binding = &particle_prefetch_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Faster Particle Prefetch (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "The game's particle drawing asks the memory for the place it will write each particle's vertices to, as soon\n"
                     "as it knows which one. May lower the CPU waiting in big battles. Same results.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "FasterSweepPrefetch",
          .binding = &sweep_prefetch_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Faster Sweep Prefetch (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "The game's check of its pending lists asks the memory for the next lists, and what the check reads first in\n"
                     "them, while it works on the current one. May lower the CPU waiting in big battles. Same results.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "WorkerThreads",
          .binding = &worker_threads_row,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 1.f,
          .label = "Worker Threads (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "How many threads the multi-threaded engine options may use, the render thread included.\n"
                     "With fewer than 8 CPU threads for the game they stay off, and they use at most half of them.",
          .labels = {"2", "4", "6", "8", "12", "16"},
          .parse = [](float value) { return std::array<float, 6>{2.f, 4.f, 6.f, 8.f, 12.f, 16.f}[static_cast<size_t>(value)]; },
      },
      new renodx::utils::settings::Setting{
          .key = "AnimationRowsWorkers",
          .binding = &animation_rows_row,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 1.f,
          .label = "Animation Rows on Workers (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "Animation setup on several threads. Same picture.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "ParallelEffectUpdate",
          .binding = &effect_update_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Parallel Effect Update (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "Updates the game's effects on several threads while a battle has many of them (arrow volleys). Same picture.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "ParallelEffectSpawns",
          .binding = &effect_spawns_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Parallel Effect Spawns (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "Lets effect particles start on worker threads too. Same picture unless the game's particle limit is reached.\n"
                     "Needs Parallel Effect Update.",
          .labels = {"Off", "On"},
          .is_enabled = [] { return effect_update_row != 0.f; },
          .is_visible = [] { return false; },
      },
      // The 32-bit add-on's row only (frozen): the port binds this key once, to its CPU page's row (ConfigureAddon).
#if !defined(_WIN64)
      new renodx::utils::settings::Setting{
          .key = "CachedParticleCount",
          .binding = &particle_count_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Cached Particle Count (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "Counts visible particles once a frame instead of once per view. Same picture.",
          .labels = {"Off", "On"},
          .is_visible = [] { return false; },
      },
#endif
#if defined(TWATTILA_DRAW_RECORDING)
      new renodx::utils::settings::Setting{
          .key = "DrawRecordingStage",
          .binding = &draw_recording_stage_row,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 6.f,
          .label = "Threaded Draw Recording (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "The game's draw calls are prepared on worker threads: less CPU time on the render thread in big battles.\n"
                     "Same picture. One Worker and Test 1-4 are slower steps, only for tracking down a problem.",
          .labels = {"Off", "Test 1", "Test 2", "Test 3", "Test 4", "One Worker", "On"},
      },
      DrawRecordingGroupRow("DrawRecordingDepthA", "Draw Recording Depth A (Private)", 0, "The depth passes' item loop."),
      DrawRecordingGroupRow("DrawRecordingColourA", "Draw Recording Colour A (Private)", 1, "The colour passes' item loop."),
      DrawRecordingGroupRow("DrawRecordingDepthB", "Draw Recording Depth B (Private)", 2, "The depth passes' per-mesh loops."),
      DrawRecordingGroupRow("DrawRecordingColourB", "Draw Recording Colour B (Private)", 3, "The colour passes' per-mesh loops."),
      new renodx::utils::settings::Setting{
          .key = "DrawRecordingFamilies",
          .binding = &draw_recording_families_row,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 255.f,
          .label = "Draw Recording B Families (Private)",
          .section = "Graphics (Experimental)",
          .tooltip = "The per-mesh dispatchers that may record (bit f: dispatcher f). A clear bit runs its meshes directly.",
          .min = 0.f,
          .max = 255.f,
          .is_visible = [] { return false; },
      },
      new renodx::utils::settings::Setting{
          .key = "ParallelInstanceFill",
          .binding = &instance_fill_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Parallel Instance Fill (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "Copies the instance data of each draw pass on the add-on's worker threads. Same picture.",
          .labels = {"Off", "On"},
          .is_visible = [] { return false; },
      },
      new renodx::utils::settings::Setting{
          .key = "FillWithDrawRecording",
          .binding = &fill_fold_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Fill With Draw Recording (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "Copies a pass's instance data on the worker threads while the draws are recorded. Needs Parallel Instance Fill"
                     " and a Threaded Draw Recording stage that uses workers. Same picture.",
          .labels = {"Off", "On"},
          .is_visible = [] { return false; },
      },
#endif
      new renodx::utils::settings::Setting{
          .key = "RayTracedSkipShadowPass",
          .binding = &shadow_pass_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          // On by default on the 64-bit port (ATN 12-07); the 32-bit games keep it off.
          .default_value = (ATTILA64 ? 1.f : 0.f),
          .label = (ATTILA64 ? "Skip the Game's Shadow Map Work" : "Skip the Game's Shadow Map Work (Experimental)"),
          .section = "Graphics (Experimental)",
          .tooltip = "With ray-traced shadows: the game stops preparing most of the shadow map draws the rays replace.\n"
                     "Less CPU time in forests and big battles.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "GraphicsBigBattleFix",
          .binding = &big_battle_fix,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Big Battle Shadow Fix",
          .section = "Graphics (Experimental)",
          .tooltip = "In huge fights the game runs out of room to animate every soldier: some shadows stretch and\n"
                     "jump around. On: while that happens, the farthest soldiers turn into sprites a bit sooner.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "GraphicsSmallSoldiersAsSprites",
          .binding = &small_soldiers_as_sprites,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Small Soldiers as Sprites (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "Soldiers turn into flat sprites once they are smaller on screen than Sprite Size, even within\n"
                     "Unit Detail's distance. Lighter for the CPU in big battles. You mostly see it with Unit Detail turned up.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "GraphicsSpriteSize",
          .binding = &sprite_size,
          .default_value = 20.f,
          .label = "Sprite Size",
          .section = "Graphics (Experimental)",
          .tooltip = "How tall soldiers are on screen when they turn into sprites. Higher: sprites nearer, lighter.",
          .min = 4.f,
          .max = 80.f,
          .format = "%.0f px",
          .is_visible = [] { return small_soldiers_as_sprites != 0.f; },
      },
      // The pixel trace (talesofarise_dlss/pixel_trace.hpp), one frame on request; its marker only while it is open.
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
          .section = "Graphics (Experimental)",
          .on_draw = [] {
            return talesofarise::pixel_trace::DrawRow(&traced_pixel, "Put the cross\non a sea or river reflection.");
          },
      },
      graphics_status,
      empty_line(),
      empty_line(),
  });
  if constexpr (ATTILA64) {
    // The port's big battle fix, right after the 32-bit row (hidden here): more pages for the game's animation cache,
    // stored by the engine plugin at the next start. A key of its own: the 32-bit row's saved 0 / 1 is no choice of
    // these. Its choices are ANIMATION_PAGE_COUNTS.
    settings.insert(
        std::next(std::ranges::find(settings, "GraphicsBigBattleFix", &renodx::utils::settings::Setting::key)),
        new renodx::utils::settings::Setting{
            .key = "GraphicsAnimationPages",
            .binding = &animation_pages_row,
            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
            .default_value = 0.f,
            .label = "Big Battle Animation Room",
            .section = "Graphics (Experimental)",
            .tooltip = "In huge fights the game runs out of room to animate every soldier: some soldiers and their\n"
                       "shadows stretch and jump around, sooner with Unit Animation Distance above 1x. More room fixes it.\n"
                       "More video memory. Applies after a restart.",
            .labels = {"Game's", "16", "32", "64"},
        });
    // pkgb 4.5, one row (B3). Its default is Grass Detail Distance's, today's look: never another one before gate GB8
    // (R-604, then G5 picks it); 1x at least, as the grass row.
    settings.insert(
        std::next(std::ranges::find(settings, "GraphicsBuildingDetail", &renodx::utils::settings::Setting::key)),
        tw::engine_tweaks::Slider(&building_models, "GraphicsBuildingModelDetail", "Building Model Detail Distance",
                                  "Buildings, props, siege pieces and ground decals keep their detailed models\n"
                                  "farther away, in battles and on the campaign map. Higher: heavier.",
                                  4.f));
    // pkgb 4.5 (B1): its default is Model Detail Distance's, today's look (the parts followed it); it changes only
    // after gate GB13 and ATN's eye.
    settings.insert(
        std::next(std::ranges::find(settings, "GraphicsObjectDetail", &renodx::utils::settings::Setting::key)),
        tw::engine_tweaks::Slider(&soldier_parts, "GraphicsSoldierPartDetail", "Soldier Part Detail Distance",
                                  "Soldiers' and characters' shields, weapons and helmets keep their detailed\n"
                                  "versions farther away, in battles and on the campaign map. Higher: heavier.",
                                  8.f));
  }

  // Appended Settings (Graphics 2 of 2's tests): one section per kind, an empty line after each.
  settings.push_back(new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::TEXT,
      .label = "Tests: each changes the game's own values (1x / Game's: unchanged). Many apply from the next\n"
               "battle or after a restart; some may do nothing or crash.",
      .section = twattila::engine_tests::GRASS,
      .tint = 0xFFD23C,
  });
  auto* grass_tests_note = settings.back();
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "GrassHeightDistance",
      .binding = &shader_injection.grass_height_distance,
      .default_value = 1.f,
      .label = "Grass Height Distance",
      .section = twattila::engine_tests::GRASS,
      .tooltip = "Grass blades shrink and fade into the ground with distance, gone at 100 m (the game's).\n"
                 "Higher: full grass farther away.",
      .min = 0.25f,
      .max = 10.f,
      .format = "%.2fx",
  });
  for (auto* setting : {tw::engine_tweaks::Slider(&grass_distance, "GraphicsGrassDistance", "Grass Detail Distance",
                                                  "Battle: grass and plants keep their fuller versions farther away, and their cells reach\n"
                                                  "farther (the game: 200 m). Heavier for the CPU. How far grass shows: Grass Height Distance.",
                                                  4.f),
                        tw::engine_tweaks::Slider(&grass_density, "GraphicsGrassDensity", "Grass Density",
                                                  "Battle: more grass and plants (the game leaves some out, more of them farther away;\n"
                                                  "2x: all of them near the camera).",
                                                  8.f)}) {
    setting->section = twattila::engine_tests::GRASS;
    settings.push_back(setting);
  }
  settings.push_back(new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::BUTTON,
      .label = "Grass Trace",
      .section = twattila::engine_tests::GRASS,
      .tooltip = "One frame of the grass into ReShade.log (in a battle, looking at where the grass ends).",
      .on_change = [] {
        twattila::graphics_hooks::TraceGrass();
        renodx::utils::log::i("[Total War] Grass trace asked: Grass Height Distance ", shader_injection.grass_height_distance);
      },
  });
  auto* grass_trace_row = settings.back();
  if constexpr (ATTILA64) {
    settings.push_back(new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "LOD Caller Trace",
        .section = twattila::engine_tests::GRASS,
        .group = "lod-caller-trace",
        .tooltip = "One frame of LOD callers into attila64_log.txt (in a battle or on the campaign map).",
        .on_change = [] {
          lod_caller_trace_asked.store(true, std::memory_order_relaxed);
          renodx::utils::log::i("[Total War] 64-bit Attila: LOD caller trace asked");
        },
    });
  }
  settings.push_back(new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::BUTTON,
      .label = "Grass Dump",
      .section = twattila::engine_tests::GRASS,
      .tooltip = "One frame of the grass's placement into tw_grass_dump_1.bin (2, 3, ...) next to the game's exe\n"
                 "(in a battle; a short pause while it writes).",
      .on_change = [] { twattila::graphics_hooks::DumpGrass(); },
  });
  auto* grass_dump_row = settings.back();
  // The port has no at-start writes (the plugin applies the audio values at the next start): its change callback does
  // nothing (Append's rows call it).
  if constexpr (ATTILA64) {
    twattila::engine_tests::Append(&settings, &engine_tests, [] {});
  } else {
    twattila::engine_tests::Append(&settings, &engine_tests, &SyncEarlyLoad);
  }

  // Appended Settings (Ambient Occlusion, Global Illumination)
  twattila::lighting_settings::Append(&settings, &shader_injection, [] { return rt_sliders.light_bounce != 0.f && twattila::feature_settings::Upscaling(aa_sliders); });

  // Appended Settings (Screen-Space Shadows, Anti-Aliasing: twattila/feature_settings.hpp)
  twattila::feature_settings::AppendSss(&settings, &sss_sliders, true);
  twattila::feature_settings::AppendAa(&settings, &aa_sliders, true, true);
  twattila::rt_scene::AppendSettings(&settings, &rt_sliders, &aa_sliders, true, true, twattila::feature_settings::AA_SECTION,
                                     &shader_injection.light_bounce_strength);
  settings.push_back(twattila::pass_timing::Button(twattila::feature_settings::AA_SECTION));
  // The G1 forward census (I0): Attila 64 alone (the 32-bit add-on is frozen).
  if constexpr (ATTILA64) {
    settings.push_back(twattila::forward_census::Button(twattila::feature_settings::AA_SECTION));
  }
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "WaterClarity",
      .binding = &twattila::water_effects::water_clarity,
      .default_value = 1.f,
      .label = "Water Clarity",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "How far you see into rivers, lakes and the sea. 1: the game's; higher: clearer water.",
      .min = 0.25f,
      .max = 16.f,
      .format = "%.2f",
  });
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "WaterCaustics",
      .binding = &twattila::water_effects::water_caustics,
      .default_value = WATER_CAUSTICS_DEFAULT,
      .label = "Water Caustics",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = (ATTILA64 ? "Sunlight bent by the waves onto the beds of rivers, lakes and shallow seas in battles.\n1: as in nature. 0: off."
                           : "Rippling light on river, lake and shallow sea beds in battles. 0: off."),
      .max = 2.f,
      .format = "%.2f",
  });
  if constexpr (ATTILA64) {
    settings.push_back(new renodx::utils::settings::Setting{
        .key = "SharperGround",
        .binding = &twattila::sharper_ground::row,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Sharper Ground (Experimental)",
        .section = twattila::feature_settings::AA_SECTION,
        .tooltip = "Keeps stones and grass blades crisp where ground textures blend, in battles and on the campaign map.\n"
                   "Does nothing at the lowest Terrain setting.",
    });
  }

  // Appended Settings (Output)
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "SwapChainEncoding",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 3.f,
        .label = "Output",
        .section = "Output (Restart Required)",
        .tooltip = "Auto: HDR10 with Windows HDR on, else SDR. Default.\n"
                   "HDR10: 10-bit. scRGB: 16-bit, 10-bit while Frame Generation is on. SDR: displays without HDR (all fixes\n"
                   "and options stay).",
        .labels = {"HDR10", "scRGB", "SDR", "Auto"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    const int value = static_cast<int>(setting->GetValue());
    twattila::output_encoding::Configure({
        .shader_encoding = &shader_injection.swap_chain_encoding,
        .setting = value,
        .first_start_without_hdr = &ApplySdrPreset,
        .recommended_preset = &ApplyRecommendedPreset,
        .follow_display = ATTILA64,
        .sdr_linear_output = &shader_injection.sdr_linear_output,
        .display_peak = [](float nits) { twattila::display_peak::Follow(nits); },
        .peak_key = twattila::display_peak::KEY,
    });
    settings.push_back(setting);
  }

  if constexpr (ATTILA64) {
    settings.push_back(new renodx::utils::settings::Setting{
        .key = "FasterTorchLight",
        .binding = &faster_torch_light_row,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Faster Torch Light (Experimental)",
        .section = "Graphics (Experimental)",
        .tooltip = "Torches and fires light only what their light can reach, not also what stands in front of it.\n"
                   "Same picture, faster with many torches, also without ray tracing.",
        .labels = {"Off", "On"},
    });
  }
  if constexpr (ATTILA64) {
    settings.push_back(new renodx::utils::settings::Setting{
        .key = "FasterGrass",
        .binding = &faster_grass_row,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Faster Grass (Experimental)",
        .section = "Graphics (Experimental)",
        .tooltip = "Each blade of grass is drawn once for both of its sides, not twice. Same picture, faster in tall grass.\n"
                   "Works while ray tracing is on.",
        .labels = {"Off", "On"},
    });
  }
  // Appended Settings (About)
  settings.insert(settings.end(), {
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "ATN's Ko-fi",
          .section = "About",
          .group = "line_1",
          .tint = 0xFF5A16,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://ko-fi.com/atnthegreat"); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "NexusMods",
          .section = "About",
          .group = "line_1",
          .tint = 0x2196F3,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://www.nexusmods.com/totalwarattila/mods/158"); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "GitHub (Downloads)",
          .section = "About",
          .group = "line_1",
          .tint = 0x6E7681,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://github.com/arshiatn/renodx/releases"); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::Methods({.gtvbao = true, .gtvbgi = true, .auto_thickness = true, .bend = true, .smaa = true,
                                               .cmaa2 = true, .sssr = true, .dnsr = ATTILA64, .detours = true, .core_math = ATTILA64, .donut = true, .meshoptimizer = ATTILA64}),
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::HELPER,
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = std::string("Build Date: ") + BUILD_DATE + " - " + BUILD_TIME,
          .section = "About",
      },
  });

  // Section titles: one colour, the engine graphics pink, the ambient occlusion, Global Illumination and screen-space
  // shadows their own (ATN).
  std::vector<std::string> engine_sections = {"Graphics (Experimental)"};
  for (const auto& test : engine_tests) {
    if (std::ranges::find(engine_sections, test.section) == engine_sections.end()) {
      engine_sections.push_back(test.section);
    }
  }
  twattila::feature_settings::SetTints(
      {"General", "Psycho V30", "PsychoV31", "PsychoV35", "Extra", "Extra (Experimental)", "Output (Restart Required)", "About"},
      engine_sections);

  // Ray Reconstruction's rows (shown while it is on, in the anti-aliasing's More Options).
  std::vector<renodx::utils::settings::Setting*> rr_inputs;
  if constexpr (ATTILA64) {
    rr_inputs.push_back(new renodx::utils::settings::Setting{
        .key = "RayReconstructionBeforeParticles",
        .binding = &color_before_row,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Picture Before Particles",
        .tooltip = "Less ghosting behind smoke and fire with Ray Reconstruction. Up to 66 MB of video memory at 4K.\n"
                   "Needs DLSS Input: Before Tone Mapping.",
        .labels = {"Off", "On"},
        .is_enabled = [] { return aa_sliders.dlss_input == 0.f; },
        .is_visible = nullptr,  // the page's condition; a setting's own default is shown always
    });
    rr_inputs.push_back(new renodx::utils::settings::Setting{
        .key = "RayReconstructionShineDetail",
        .binding = &shine_detail_row,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Shine Detail (RTX Remix)",
        .tooltip = "RTX Remix's own way to tell Ray Reconstruction how much a surface shines. In our test the edge between\n"
                   "smooth and rough things got a little cleaner at 4K without upscaling, but fine patterns on metal came out wrong.",
        .labels = {"Off", "On"},
        .is_visible = nullptr,
    });
    // Before the page takes its rows: these two stand beside its other shadow rows, and wait for the plugin as they do.
    settings.insert(std::ranges::find(settings, "GraphicsShadowMapSize", &renodx::utils::settings::Setting::key),
                    new renodx::utils::settings::Setting{
                        .key = "GraphicsSteadyShadowMaps",
                        .binding = &steady_shadow_maps_row,
                        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                        .default_value = STEADY_SHADOW_MAPS_DEFAULT,
                        .label = "Steady Shadow Maps",
                        .section = "Graphics (Experimental)",
                        .tooltip = "Shadow edges stay still while the camera moves. Shadows farther than about 50 m get softer and\n"
                                   "start a little away from their objects: Shadow Map Size 8192 makes up for it, 2048 (until a\n"
                                   "restart, or with the UI 4K mod) makes it stronger. In battles, without ray-traced shadows.",
                        .labels = {"Off", "On"},
                    });
    settings.push_back(new renodx::utils::settings::Setting{
        .key = "RayTracingSoldiersOutOfView",
        .binding = &soldiers_out_of_view_row,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = twattila::soldier_reach::DEFAULT_PLACE,
        .label = "Soldiers Out of View",
        .section = "Graphics (Experimental)",
        .tooltip = "Battles: soldiers up to this far outside the picture still cast shadows and show in reflections.\n"
                   "Farther: heavier. In very big battles the distance shrinks by itself.",
        .labels = {"Off", "50 m", "100 m", "200 m", "All"},
    });
  }
  // Graphics 1 of 2's layout (graphics_page.hpp), then Settings Mode's pages.
  twattila::graphics_page::Apply(&settings, {.aa = &aa_sliders, .sss = &sss_sliders, .rt = &rt_sliders, .ssao_mode = &shader_injection.ssao_mode,
                                             .light_bounce_strength = &shader_injection.light_bounce_strength,
                                             .ssr_hierarchical = &shader_injection.ssr_hierarchical, .anti_lag = (ATTILA64 ? &twattila::anti_lag::row : nullptr),
                                             .has_amd_reflections = ATTILA64,
                                             .smoke_strength = &smoke_map_sliders.strength, .smoke_quality = &smoke_map_sliders.quality,
                                             .lod_bias_trilinear = &lod_bias_trilinear_row,
                                             .rays_untraced_casters = &rays_untraced_casters_row,
#ifdef TWATTILA_HIT_MATERIALS
                                             .rays_hit_materials = &twattila::rt_material::surfaces.row,
#endif
#if defined(TWATTILA_HIT_MATERIALS) && defined(TWATTILA_SMOOTH_EDGES_ROW)  // tests alone, until its form is chosen
                                             .rays_smooth_edges = &rt_sliders.smooth_edges,
#endif
                                             .engine_code = &engine_code_row, .rr_inputs = rr_inputs,
                                             .hud_layer = (ATTILA64 ? &aa_sliders.hud_layer : nullptr),
                                             .fetch_soldier_vertices = (ATTILA64 ? &fetch_soldier_vertices_row : nullptr),
                                             .motion_precision = &motion_precision_row,
                                             .path_torches = true, .torch_di = ATTILA64,
                                             // The slider's place only with a helper that has ReSTIR PT.
                                             .unified = ATTILA64 && twattila::dlaa_bridge::RT_UNIFIED_PATHS,
                                             .river_mirror = ATTILA64 && twattila::dlaa_bridge::RT_WATER_HITS,
                                             .nrd_exact = ATTILA64,
                                             .keep_seen_casters = ATTILA64,
                                             .quality_levels = ATTILA64,
                                             .texts = &PAGE_TEXTS,
                                             .has_dlss_auto = true, .has_dlss_input = ATTILA64, .has_dlss_sharpness = true,
                                             .sprites_every_ray = ATTILA64,
                                             .water_caustics_preset = WATER_CAUSTICS_DEFAULT});
  if constexpr (ATTILA64) {
    namespace plugin = twattila::attila64_plugin;
    // The game-code rows wait for the 64-bit engine plugin: wrapped (never replaced) before AssignPages wraps them in
    // turn, so a row the plugin brings back lands on its own page. Their keys stay: saved values come back with the rows.
    // A row bound to an engine value option (the tests: TWEAKS) shows only once every value of it was found.
    const std::array<const renodx::utils::settings::Setting*, 4> keyless_rows = {ui_mod_row, graphics_status, grass_trace_row,
                                                                                 grass_dump_row};
    for (auto* setting : settings) {
      std::optional<PortRow> port_row = port_row_of(*setting);
      if (!port_row.has_value()) {
        if (std::ranges::find(keyless_rows, setting) == keyless_rows.end()) continue;
        port_row = PortRow{};
      }
      setting->is_visible = [port_row = *port_row, own = setting->is_visible] {
        return port_row.Shown() && (own == nullptr || own());
      };
    }
    // The tests' empty lines and their note, and the Experimental note: only while a value or plugin row of their section
    // shows (an all-hidden section draws no header; the grass section's Grass Height Distance shows without the plugin,
    // its note only with a grass row the plugin offers).
    for (auto* setting : settings) {
      if (setting != note
          && (!setting->key.empty() || setting->value_type != renodx::utils::settings::SettingValueType::TEXT
              || std::ranges::none_of(engine_tests, [setting](const twattila::engine_tests::EngineTest& test) {
                   return test.section == setting->section;
                 }))) {
        continue;
      }
      std::vector<const renodx::utils::settings::Setting*> section_rows;
      std::ranges::copy_if(settings, std::back_inserter(section_rows), [setting](const renodx::utils::settings::Setting* other) {
        return other->section == setting->section
               && (std::ranges::any_of(graphics_options,
                                       [other](const tw::engine_tweaks::Option* option) {
                                         return other->binding == &option->scale;
                                       })
                   || std::ranges::any_of(GAME_CODE_ROWS, [other](const GameCodeRow& row) {
                        return row.plugin_row != PluginRow::NONE && !other->key.empty() && other->key == row.match;
                      }));
      });
      setting->is_visible = [section_rows = std::move(section_rows)] {
        return std::ranges::any_of(section_rows, [](const renodx::utils::settings::Setting* row) {
          return row->is_visible == nullptr || row->is_visible();
        });
      };
    }
    constexpr uint32_t RESTART_TINT = 0xFF4F4F;  // the UI 4K Mod Compatibility row's restart text
    // The audio rows' restart note, after the last of them (before the section's empty line).
    settings.insert(std::ranges::find_if(settings,
                                         [](const renodx::utils::settings::Setting* setting) {
                                           return setting->section == twattila::engine_tests::AUDIO && setting->key.empty();
                                         }),
                    new renodx::utils::settings::Setting{
                        .value_type = renodx::utils::settings::SettingValueType::TEXT,
                        .label = RESTART_NOW,
                        .section = twattila::engine_tests::AUDIO,
                        .tint = RESTART_TINT,
                        .is_visible = [] { return twattila::attila64_plugin_link::ValuesPending(); },
                    });
    // Shadow Map Size's restart note, right after its row and in its section (the plugin patches the sizes at the next
    // start): while the row shows.
    const auto shadow_map_row = std::ranges::find(settings, "GraphicsShadowMapSize", &renodx::utils::settings::Setting::key);
    settings.insert(std::next(shadow_map_row),
                    new renodx::utils::settings::Setting{
                        .value_type = renodx::utils::settings::SettingValueType::TEXT,
                        .label = RESTART_NOW,
                        .section = (*shadow_map_row)->section,
                        .tint = RESTART_TINT,
                        .is_visible = [row = *shadow_map_row] {
                          return (row->is_visible == nullptr || row->is_visible())
                                 && twattila::attila64_plugin_link::ShadowMapSizePending();
                        },
                    });
    // Two Shadow Cascades Under Rays': its row hides without the rays' shadows, and just then the game's shadows still have this
    // start's two cascades. So the note goes by the pending state alone and names the row.
    const auto shadow_cascades_setting = std::ranges::find(settings, "RayTracedShadowCascades", &renodx::utils::settings::Setting::key);
    settings.insert(std::next(shadow_cascades_setting),
                    new renodx::utils::settings::Setting{
                        .value_type = renodx::utils::settings::SettingValueType::TEXT,
                        .label = "Two Shadow Cascades Under Rays: restart the game now to apply the change!",
                        .section = (*shadow_cascades_setting)->section,
                        .tint = RESTART_TINT,
                        .is_visible = [] { return twattila::attila64_plugin_link::ShadowCascadesPending(); },
                    });
    // The animation pages row's restart note the same way as Shadow Map Size's (the plugin stores the count at the next start).
    const auto animation_pages_setting =
        std::ranges::find(settings, "GraphicsAnimationPages", &renodx::utils::settings::Setting::key);
    settings.insert(std::next(animation_pages_setting),
                    new renodx::utils::settings::Setting{
                        .value_type = renodx::utils::settings::SettingValueType::TEXT,
                        .label = RESTART_NOW,
                        .section = (*animation_pages_setting)->section,
                        .tint = RESTART_TINT,
                        .is_visible = [row = *animation_pages_setting] {
                          return (row->is_visible == nullptr || row->is_visible())
                                 && twattila::attila64_plugin_link::AnimationPagesPending();
                        },
                    });
    // The plugin's note in graphics_status's place (the engine values it reports are the 32-bit game's): one row per
    // lookup result, at most one shown.
    auto note_at = std::ranges::find(settings, graphics_status);
    for (const PluginNote& note : PLUGIN_NOTES) {
      note_at = std::next(settings.insert(
          note_at, new renodx::utils::settings::Setting{
                       .value_type = renodx::utils::settings::SettingValueType::TEXT,
                       .label = note.label,
                       .section = graphics_status->section,
                       .tint = twattila::graphics_page::WARNING_TINT,
                       .is_visible = [note] {
                         const twattila::attila64_plugin_link::Found result = twattila::attila64_plugin_link::Result();
                         if (result != note.found) return false;
                         if (result != twattila::attila64_plugin_link::Found::READY) return true;
                         if (twattila::attila64_plugin_link::BlockV2()) {
                           return !note.v1_block && twattila::attila64_plugin_link::OptionsRefused();
                         }
                         return note.v1_block;
                       },
                   }));
    }
    // Engine Performance Fix's FrameBridge upscaling (beside this mod's helper) and its waving flags, as this start has
    // them: warnings at the top of General. FrameBridge's warning gives way to its note once the add-on set it to Off.
    settings.insert(
        std::ranges::find(settings, "General", &renodx::utils::settings::Setting::section),
        {
            twattila::graphics_page::Note(
                "FrameBridge upscaling is on: untick Upscaling in the start window. It clashes with this mod's DLSS and "
                "frame generation.",
                "General", twattila::graphics_page::WARNING_TINT,
                [] {
                  return framebridge_on.load(std::memory_order_relaxed) && twattila::dlaa_bridge::HelperInstalled()
                         && !framebridge_off_next_start.load(std::memory_order_relaxed);
                }),
            twattila::graphics_page::Note(
                "FrameBridge upscaling is turned off from the next start: it clashes with this mod's DLSS.",
                "General", twattila::graphics_page::NOTICE_TINT,
                [] { return framebridge_off_next_start.load(std::memory_order_relaxed); }),
            twattila::graphics_page::Note(
                "Waving flags (Engine Performance Fix) is on: flags and props smear with DLSS, FSR, XeSS and TAA. Untick "
                "Waving flags in the start window.",
                "General", twattila::graphics_page::WARNING_TINT,
                [] { return waving_flags_on.load(std::memory_order_relaxed); }),
        });
    // The CPU page (Settings Mode 3), its section "CPU": every CPU row of this mod on the port, new CPU rows too (live
    // rows plain, a restart-only one with "(restart)" in its label and its restart note after it, a row live one way and
    // restart-only the other with "(restart)" in its label and its tooltip saying which: Fewer Constant Uploads). Then
    // the Engine Performance Fix's and the start window's sections (their files' rows, below). Each row's tooltip (ATN
    // 12-15): what it does, then a "+" line with its gain and "-" with its cost or risk; numbers only where measured.
    constexpr const char* CPU_SECTION = "CPU";
    std::vector<renodx::utils::settings::Setting*> cpu_rows;
    // Keep Battle Core Free and its status line, while the plugin offers the CPU row and built its battle part (state 0:
    // not built). The graphics preset buttons leave the row alone (not a look setting); it is saved per preset slot like
    // every row.
    const auto battle_core_shown = [] {
      return GameCodeRowShown(PluginRow::CPU_PLACEMENT)
             && ((twattila::attila64_plugin_link::BattleCoreStatus() >> plugin::CORE_STATE_SHIFT)
                 & plugin::CORE_FIELD_MASK)
                    != 0;
    };
    cpu_rows.insert(
        cpu_rows.end(),
        {
            new renodx::utils::settings::Setting{
                .key = "KeepBattleCoreFree",
                .binding = &keep_battle_core_row,
                .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                .default_value = KEEP_BATTLE_CORE_DEFAULT,
                .label = "Keep Battle Core Free",
                .section = CPU_SECTION,
                .tooltip = "The battle simulation gets a CPU core to itself (8+ cores). If it says stopped, restart the game.\n"
                           "+ Big battles run faster, together with Keep Render Core Free. - fps can drop a little.",
                .labels = {"Off", "On"},
                .is_visible = battle_core_shown,
            },
            new renodx::utils::settings::Setting{
                .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
                .section = CPU_SECTION,
                .on_draw = [] {
                  const uint64_t status = twattila::attila64_plugin_link::BattleCoreStatus();
                  const auto field = [status](uint32_t shift) {
                    return static_cast<uint32_t>(status >> shift) & plugin::CORE_FIELD_MASK;
                  };
                  const uint32_t state = field(plugin::CORE_STATE_SHIFT);
                  // A state appended by a newer plugin: no line.
                  if (state >= plugin::CORE_STATE_COUNT) return false;
                  const uint32_t logical_a = field(plugin::CORE_LOGICAL_A_SHIFT);
                  const uint32_t logical_b = field(plugin::CORE_LOGICAL_B_SHIFT);
                  const auto error =
                      static_cast<uint32_t>((status >> plugin::CORE_ERROR_SHIFT) & plugin::CORE_ERROR_MASK);
                  // WAITING also holds while the row is off: the plugin waits for its bit.
                  const bool off = (state == plugin::CORE_WAITING && keep_battle_core_row == 0.f);
                  const char* format = (off ? "off" : CORE_STATE_TEXTS[state]);
                  ImGui::TextWrapped("Battle core: %s",
                                     std::vformat(format, std::make_format_args(logical_a, logical_b, error)).c_str());
                  return false;
                },
                .is_visible = battle_core_shown,
            },
        });
    // Keep Render Core Free (its 32-bit place: Graphics (Experimental)) and its status line the same way, for the render
    // part (render_core_status), once its A/B measured it. The toggle hides with RenderCore=0 (the plugin's own off for
    // the process: the row cannot turn it on); its line says so.
    const auto render_core_state = [] {
      return (twattila::attila64_plugin_link::RenderCoreStatus() >> plugin::CORE_STATE_SHIFT) & plugin::CORE_FIELD_MASK;
    };
    const auto render_core_shown = [render_core_state] {
      return RENDER_CORE_ROW_MEASURED && GameCodeRowShown(PluginRow::CPU_PLACEMENT) && render_core_state() != 0;
    };
    const auto render_core = std::ranges::find(settings, "KeepRenderCoreFree", &renodx::utils::settings::Setting::key);
    renodx::utils::settings::Setting* render_core_row = *render_core;
    settings.erase(render_core);
    render_core_row->label = "Keep Render Core Free";
    render_core_row->section = CPU_SECTION;
    render_core_row->tooltip = "The render thread gets a CPU core to itself (8+ cores). If it says stopped, restart the game.\n"
                               "+ Big battles run faster, together with Keep Battle Core Free. - fps can drop a little.";
    render_core_row->is_visible = [render_core_shown, render_core_state] {
      return render_core_shown() && render_core_state() != plugin::CORE_OFF_INI;
    };
    cpu_rows.insert(
        cpu_rows.end(),
        {
            render_core_row,
            new renodx::utils::settings::Setting{
                .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
                .section = CPU_SECTION,
                .on_draw = [] {
                  const uint32_t status = twattila::attila64_plugin_link::RenderCoreStatus();
                  const auto field = [status](uint32_t shift) { return (status >> shift) & plugin::CORE_FIELD_MASK; };
                  const uint32_t state = field(plugin::CORE_STATE_SHIFT);
                  // A state appended by a newer plugin: no line.
                  if (state >= plugin::CORE_STATE_COUNT) return false;
                  const uint32_t logical_a = field(plugin::CORE_LOGICAL_A_SHIFT);
                  const uint32_t logical_b = field(plugin::CORE_LOGICAL_B_SHIFT);
                  const uint32_t error = field(plugin::RENDER_ERROR_SHIFT);
                  const char* format = CORE_STATE_TEXTS[state];
                  switch (state) {
                    // WAITING, and WITH_BATTLE (a battle core gate or end), also hold while the bit is clear (the row
                    // Off, or the plugin's default kept): off then.
                    case plugin::CORE_WAITING:
                    case plugin::CORE_WITH_BATTLE:
                      if (!twattila::attila64_plugin_link::RenderCoreWanted()) {
                        format = "off";
                      }
                      break;
                    // The shared text says the core is kept free; this one is the render thread's.
                    case plugin::CORE_ACTIVE:
                      format = "on: logical CPUs {0} + {1} kept for the render thread";
                      break;
                    // One byte: RENDER_ERROR_LARGE stands for a larger error, which the plugin's log has.
                    case plugin::CORE_FAILED:
                      if (error == plugin::RENDER_ERROR_LARGE) {
                        format = "stopped: Windows refused (see attila64_log.txt)";
                      }
                      break;
                    default:
                      break;
                  }
                  ImGui::TextWrapped("Render core: %s",
                                     std::vformat(format, std::make_format_args(logical_a, logical_b, error)).c_str());
                  return false;
                },
                .is_visible = render_core_shown,
            },
        });
    // Effects on All Cores (PK9 7.3 / 10; the 32-bit Parallel Effect Update / Spawns stay hidden here: GAME_CODE_ROWS),
    // live: shown while the plugin offers its walk hook and its loader slot's verdict is OK.
    cpu_rows.push_back(new renodx::utils::settings::Setting{
        .key = "EffectsOnAllCores",
        .binding = &effects_on_all_cores_row,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = EFFECTS_ON_ALL_CORES_DEFAULT,
        .label = "Effects on All Cores",
        .section = CPU_SECTION,
        .tooltip = "Runs battle effects on all CPU cores. Automatic: only where many are active.\n"
                   "+ Higher fps in big battles. - Small effect details can change; more CPU threads busy.",
        .labels = {"Off", "Automatic", "On"},
        .is_visible = [] {
          return GameCodeRowShown(PluginRow::PARALLEL_EFFECTS)
                 && (PLUGIN_READY_FORCED || twattila::attila64_plugin_link::EffectsSlotOk());
        },
    });
    // The engine rows (PK8 11.1 Faster Battle Step, PK8 Stage B 14 Multithreaded Collisions, P8 Battle Hand-over) and
    // their status lines, live, while the plugin built the row's lane (0: not built), once their batch measured them.
    // The toggle hides while the row cannot run (its key 0 in the plugin's ini, the game's code differs, a spot another
    // mod changes holds unknown bytes, or a newer plugin's state); its line says why. ours: a multiplayer battle keeps
    // the toggle, because that state lasts one battle and the player must reach Off from it (the hand-over point still
    // refuses multiplayer). The graphics preset buttons leave the rows alone (not look settings). A row its batch has not
    // measured yet shows greyed out reading Off, with no status line (ATN 12-09: a reminder, not hidden): its saved
    // value stays in the ini and waits, and nothing is written to the plugin for it.
    struct EngineRow {
      const char* key = nullptr;
      float* binding = nullptr;
      float default_value = 0.f;
      const char* label = nullptr;
      const char* tooltip = nullptr;
      PluginRow plugin_row = PluginRow::NONE;
      uint32_t lane_shift = 0;
      const EngineTexts* texts = nullptr;
      const char* status_prefix = nullptr;
      bool measured = false;
    };
    const auto add_engine_row = [&cpu_rows](const EngineRow& row) {
      const auto lane_built = [row] {
        return twattila::attila64_plugin_link::Result() == twattila::attila64_plugin_link::Found::READY
               && twattila::attila64_plugin_link::EngineLaneState(row.lane_shift) != 0;
      };
      const auto status_shown = [row, lane_built] { return row.measured && lane_built(); };
      cpu_rows.insert(
          cpu_rows.end(),
          {
              new renodx::utils::settings::Setting{
                  .key = row.key,
                  .binding = row.binding,
                  .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                  .default_value = row.default_value,
                  .label = row.label,
                  .section = CPU_SECTION,
                  .tooltip = std::string(row.tooltip) + (row.measured ? "" : "\nWaits for its in-game test."),
                  // Not measured: both labels Off, so a saved On reads Off without being changed in the ini.
                  .labels = {"Off", (row.measured ? "On" : "Off")},
                  .is_enabled = [row] { return row.measured; },
                  .is_visible = [row, lane_built] {
                    const uint32_t state = twattila::attila64_plugin_link::EngineLaneState(row.lane_shift);
                    // NOT_USED_YET .. OFF and MULTIPLAYER: the states that can run (lane_built: not 0).
                    return lane_built() && GameCodeRowShown(row.plugin_row)
                           && (state <= plugin::ENGINE_OFF || state == plugin::ENGINE_MULTIPLAYER);
                  },
              },
              new renodx::utils::settings::Setting{
                  .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
                  .section = CPU_SECTION,
                  .on_draw = [row] {
                    const uint32_t state = twattila::attila64_plugin_link::EngineLaneState(row.lane_shift);
                    // 0 (not built) or a state appended by a newer plugin: no line.
                    if (state == 0 || state >= row.texts->size()) return false;
                    const char* text = (*row.texts)[state];
                    // The plugin changes its lane at the hook's next call: the row's Off reads off at once (in a
                    // multiplayer battle's state too), its On as the plugin's next state (OFF -> NOT_USED_YET).
                    if (*row.binding == 0.f && (state < plugin::ENGINE_OFF || state == plugin::ENGINE_MULTIPLAYER)) {
                      text = (*row.texts)[plugin::ENGINE_OFF];
                    } else if (*row.binding != 0.f && state == plugin::ENGINE_OFF) {
                      text = (*row.texts)[plugin::ENGINE_NOT_USED_YET];
                    }
                    ImGui::TextWrapped("%s: %s", row.status_prefix, text);
                    return false;
                  },
                  .is_visible = status_shown,
              },
          });
    };
    add_engine_row({
        .key = "FasterBattleStep",
        .binding = &faster_battle_step_row,
        .default_value = FASTER_BATTLE_STEP_DEFAULT,
        .label = "Faster Battle Step",
        .tooltip = "Speeds up how units steer around each other in big battles. Same battle results.\n"
                   "+ Less slow motion in big battles. - Uses a little more memory.",
        .plugin_row = PluginRow::BATTLE_STEP,
        .lane_shift = plugin::ENGINE_STEP_SHIFT,
        .texts = &BATTLE_STEP_TEXTS,
        .status_prefix = "Battle step",
        .measured = BATTLE_STEP_ROW_MEASURED,
    });
    // src: PK8 Stage B 14 (name, the tooltip's first line; the texts in CONTACT_SPLIT_TEXTS); the default the plugin's
    // (On, ATN 12-06).
    add_engine_row({
        .key = "MultithreadedCollisions",
        .binding = &multithreaded_collisions_row,
        .default_value = MULTITHREADED_COLLISIONS_DEFAULT,
        .label = "Multithreaded Collisions",
        .tooltip = "Checks soldier collisions on more CPU threads. Same battle results.\n"
                   "+ Faster big battles, together with Collision Prefetch. - A siege can lose a little fps.",
        .plugin_row = PluginRow::CONTACT_SPLIT,
        .lane_shift = plugin::ENGINE_SPLIT_SHIFT,
        .texts = &CONTACT_SPLIT_TEXTS,
        .status_prefix = "Collisions",
        .measured = CONTACT_SPLIT_ROW_MEASURED,
    });
    // src: p8.md 8.3 (name, the tooltip's first line, prefix). deviation: from its `Off` / `Safe` choices, because the
    // plugin has one point (Safe) and no Full: the engine rows' Off / On, On being the Safe point. The default the
    // plugin's (On, ATN 12-15).
    add_engine_row({
        .key = "BattleHandOver",
        .binding = &battle_hand_over_row,
        .default_value = BATTLE_HAND_OVER_DEFAULT,
        .label = "Battle Hand-over (Experimental)",
        .tooltip = "Hands a finished battle step to the frame sooner. Single player only.\n"
                   "+ Faster big battles, about the same frame times. - Experimental: report crashes.",
        .plugin_row = PluginRow::HAND_OVER,
        .lane_shift = plugin::ENGINE_HAND_OVER_SHIFT,
        .texts = &HAND_OVER_TEXTS,
        .status_prefix = "Hand-over",
        .measured = twattila::attila64_plugin_link::HAND_OVER_ROW_MEASURED,
    });
    // The renderer's CPU row (its 32-bit place: Graphics 2 of 2). Fewer Driver Waits stays there, hidden (GAME_CODE_ROWS).
    const auto moved = std::ranges::find(settings, "FewerConstantUploads", &renodx::utils::settings::Setting::key);
    (*moved)->section = CPU_SECTION;
    (*moved)->tooltip = "The mod's shader settings go to the GPU once a frame instead of before every draw. Same results.\n"
                        "+ Less graphics driver work on the render thread. - No clear gain in our test; Off needs a restart.";
    cpu_rows.push_back(*moved);
    settings.erase(moved);
    // The game code row (its 32-bit place: Ray Tracing's More Options), restart-only: the plugin writes its code at its
    // init. Shown while the plugin offers the row (a player's Off keeps it offered), its restart note after it.
    const auto game_code = std::ranges::find(settings, "FasterGameCpuCode", &renodx::utils::settings::Setting::key);
    renodx::utils::settings::Setting* game_code_row = *game_code;
    settings.erase(game_code);
    game_code_row->label = "Faster Game CPU Code (restart)";
    game_code_row->section = CPU_SECTION;
    game_code_row->tooltip = "Faster versions of some of the game's own CPU code, same results. Many rows below need it.\n"
                             "+ Less CPU time in big battles. - Patches the game's code: if the game crashes, try it Off.";
    game_code_row->is_visible = [] { return GameCodeRowShown(PluginRow::GAME_CODE); };
    cpu_rows.insert(cpu_rows.end(),
                    {
                        game_code_row,
                        new renodx::utils::settings::Setting{
                            .value_type = renodx::utils::settings::SettingValueType::TEXT,
                            .label = RESTART_NOW,
                            .section = CPU_SECTION,
                            .tint = RESTART_TINT,
                            .is_visible = [row = game_code_row] {
                              return row->is_visible() && twattila::attila64_plugin_link::GameCodePending();
                            },
                        },
                    });
    // The restart-only on / off rows and their restart notes (the plugin reads their [Attila64Plugin.Values] keys at
    // its init: attila64_plugin_link::MirrorSwitch): each shown while the plugin offers its row. The graphics preset
    // buttons leave them alone. A greyed row shows no restart note (its change does not apply). A row with an `isa_row`
    // is hidden where the CPU lacks its instruction set and greyed with that rule's tooltip where Windows keeps the
    // set's state off or where the Engine Performance Fix 7.7.1 is not loaded and the row needs it: Faster Engine Fix
    // Conversions always, AVX-512 Game Code only where AVX-512VL is not usable
    // (cpu_isa.hpp IsaRowFor, perffix_module.hpp PerfFixRowFor; both read once).
    struct SwitchRow {
      const char* key = nullptr;
      float* binding = nullptr;
      float default_value = 0.f;
      const char* label = nullptr;
      const char* tooltip = nullptr;
      PluginRow plugin_row = PluginRow::NONE;
      twattila::attila64_plugin_link::RestartSwitch restart_switch = twattila::attila64_plugin_link::RestartSwitch::COUNT;
      std::function<bool()> is_enabled = [] { return true; };
      twattila::attila64_plugin::cpu_isa::IsaRow isa_row = {.shown = true, .enabled = true};
    };
    namespace cpu_isa = twattila::attila64_plugin::cpu_isa;
    namespace perffix_module = twattila::attila64_plugin::perffix_module;
    const cpu_isa::IsaSupport isa_support = cpu_isa::SupportedIsa(cpu_isa::ReadCpuFeatures());
    const cpu_isa::IsaRow avx2_row = cpu_isa::IsaRowFor(isa_support.avx2);
    const perffix_module::ModuleState perffix_state = perffix_module::PerfFixModuleState();
    constexpr std::array<const char*, 3> PERFFIX_STATE_WORDS = {"not loaded", "another version", "7.7.1"};
    static_assert(perffix_module::PERFFIX_771 == PERFFIX_STATE_WORDS.size() - 1 && perffix_module::PERFFIX_NOT_LOADED == 0);
    renodx::utils::log::i("[Total War] 64-bit Attila: perffix module: ", PERFFIX_STATE_WORDS[perffix_state]);
    // AVX-512 Game Code: the sprite rows' AVX-512 stub needs no PerfFix, so where AVX-512VL is usable the row is the
    // instruction set's own; else its one piece is the PerfFix blocks' rounding form, which needs PerfFix 7.7.1.
    const cpu_isa::IsaRow avx512f_row = cpu_isa::IsaRowFor(isa_support.avx512f);
    const cpu_isa::IsaRow avx512_row = ((isa_support.avx512vl == cpu_isa::ISA_USABLE)
                                            ? avx512f_row
                                            : perffix_module::PerfFixRowFor(avx512f_row, perffix_state));
    // Faster Engine Fix Conversions writes the rounding form alone, which needs AVX-512F.
    const cpu_isa::IsaRow perffix_row = perffix_module::PerfFixRowFor(avx512f_row, perffix_state);
    const bool perffix_771 = perffix_state == perffix_module::PERFFIX_771;
    // Without PerfFix 7.7.1 the AVX-512 row's one piece is the sprite rows' AVX-512 stub, which AVX2 Game Code off
    // keeps out: its tooltip says what it needs then.
    static const std::string avx512_tooltip =
        std::string("Uses AVX-512 for faster game code on CPUs that have it, same results.")
        + (perffix_771 ? "" : " Needs AVX2 Game Code.")
        + "\n+ A little less CPU time. - Some CPUs slow down with it: turn off if battles run slower.";
    const auto add_switch_row = [&cpu_rows, RESTART_TINT](const SwitchRow& row) {
      const auto shown = [plugin_row = row.plugin_row, isa_shown = row.isa_row.shown] {
        return isa_shown && GameCodeRowShown(plugin_row);
      };
      cpu_rows.insert(cpu_rows.end(),
                      {
                          new renodx::utils::settings::Setting{
                              .key = row.key,
                              .binding = row.binding,
                              .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                              .default_value = row.default_value,
                              .label = row.label,
                              .section = CPU_SECTION,
                              .tooltip = ((row.isa_row.greyed_tooltip != nullptr) ? row.isa_row.greyed_tooltip : row.tooltip),
                              .labels = {"Off", "On"},
                              .is_enabled = row.is_enabled,
                              .is_visible = shown,
                          },
                          new renodx::utils::settings::Setting{
                              .value_type = renodx::utils::settings::SettingValueType::TEXT,
                              .label = RESTART_NOW,
                              .section = CPU_SECTION,
                              .tint = RESTART_TINT,
                              .is_visible = [shown, is_enabled = row.is_enabled, restart_switch = row.restart_switch] {
                                return shown() && is_enabled()
                                       && twattila::attila64_plugin_link::SwitchPending(restart_switch);
                              },
                          },
                      });
    };
    // The game code row's pieces, after it: greyed while Faster Game CPU Code is off (the plugin then writes none of
    // them), Faster Line Of Sight also while AVX2 Game Code is off or unusable.
    const auto game_code_on = [] { return engine_code_row != 0.f; };
    add_switch_row({
        .key = "GameCodeAvx2",
        .binding = &game_code_avx2_row,
        .default_value = AVX2_GAME_CODE_DEFAULT,
        .label = "AVX2 Game Code (restart)",
        .tooltip = "Lets the faster game code use AVX2 on CPUs that have it. Needs Faster Game CPU Code.\n"
                   "+ Less CPU time for sprite soldiers, same results. - No faster battles or fps on its own.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::GAME_CODE_AVX2,
        .is_enabled = [avx2_usable = avx2_row.enabled, game_code_on] { return avx2_usable && game_code_on(); },
        .isa_row = avx2_row,
    });
    add_switch_row({
        .key = "SoldiersAhead",
        .binding = &soldiers_ahead_row,
        .default_value = SOLDIERS_AHEAD_DEFAULT,
        .label = "Load Soldiers Ahead (restart)",
        .tooltip = "Loads the next soldiers into the CPU's cache before the game draws them. Needs Faster Game CPU Code.\n"
                   "+ Less waiting for memory in big battles, same picture. - Not measured in small battles.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::SOLDIERS_AHEAD,
        .is_enabled = game_code_on,
    });
    add_switch_row({
        .key = "PartCopyWide",
        .binding = &part_copy_row,
        .default_value = PART_COPY_DEFAULT,
        .label = "Faster Soldier Part Copy (restart)",
        .tooltip = "Copies each soldier part's draw data in fewer, wider steps. Needs Faster Game CPU Code and AVX2 Game Code.\n"
                   "+ Fewer memory writes for every soldier part, same picture. - Only a small gain.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::PART_COPY,
        .is_enabled = [avx2_usable = avx2_row.enabled, game_code_on] {
          return avx2_usable && game_code_on() && game_code_avx2_row != 0.f;
        },
        .isa_row = avx2_row,
    });
    add_switch_row({
        .key = "PoseMultiply",
        .binding = &soldier_bones_row,
        .default_value = FASTER_SOLDIER_BONES_DEFAULT,
        .label = "Faster Soldier Bones (restart)",
        .tooltip = "Places soldiers' bones with AVX2 code. Needs Faster Game CPU Code and AVX2 Game Code.\n"
                   "+ Built to cut CPU work for every soldier, same picture. - No sure gain in our game tests.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::POSE_MULTIPLY,
        .is_enabled = [avx2_usable = avx2_row.enabled, game_code_on] {
          return avx2_usable && game_code_on() && game_code_avx2_row != 0.f;
        },
        .isa_row = avx2_row,
    });
    add_switch_row({
        .key = "LineOfSightLanes",
        .binding = &los_lanes_row,
        .default_value = FASTER_LINE_OF_SIGHT_DEFAULT,
        .label = "Faster Line Of Sight (restart)",
        .tooltip = "Speeds up the game's visibility checks with AVX2. Needs Faster Game CPU Code and AVX2 Game Code.\n"
                   "+ The checks take much less time, same results. - No faster battles or fps in our game tests.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::LOS_LANES,
        .is_enabled =
            [avx2_usable = avx2_row.enabled, game_code_on] {
              return avx2_usable && game_code_on() && game_code_avx2_row != 0.f;
            },
        .isa_row = avx2_row,
    });
    add_switch_row({
        .key = "GameCodeAvx512",
        .binding = &game_code_avx512_row,
        .default_value = (twattila::attila64_plugin::GAME_CODE_AVX512_DEFAULT != 0 ? 1.f : 0.f),
        .label = "AVX-512 Game Code (restart)",
        .tooltip = avx512_tooltip.c_str(),
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::GAME_CODE_AVX512,
        // Enabled while one of the row's two pieces can apply: the sprite rows' AVX-512 stub (AVX-512VL usable, AVX2
        // Game Code on) or the rounding form over PerfFix 7.7.1's blocks (Faster Engine Fix Conversions on).
        .is_enabled =
            [usable = avx512_row.enabled, vl_usable = (isa_support.avx512vl == cpu_isa::ISA_USABLE), perffix_771,
             game_code_on] {
              return usable && game_code_on()
                     && ((vl_usable && game_code_avx2_row != 0.f) || (perffix_771 && perffix_blocks_row != 0.f));
            },
        .isa_row = avx512_row,
    });
    add_switch_row({
        .key = "PerfFixBlocks",
        .binding = &perffix_blocks_row,
        .default_value = (twattila::attila64_plugin::PERFFIX_BLOCKS_DEFAULT != 0 ? 1.f : 0.f),
        .label = "Faster Engine Fix Conversions (restart)",
        .tooltip = "A faster form of the Engine Performance Fix's float-to-integer blocks on AVX-512 CPUs. Same results.\n"
                   "+ Built to cut the battle's CPU time. - No sure gain in our game tests.\n"
                   "Steps aside once the fix ships the same form. Needs Faster Game CPU Code and AVX-512 Game Code.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::PERFFIX_BLOCKS,
        .is_enabled =
            [usable = perffix_row.enabled, game_code_on] {
              return usable && game_code_on() && game_code_avx512_row != 0.f;
            },
        .isa_row = perffix_row,
    });
    add_switch_row({
        .key = "SqrtInPlace",
        .binding = &sqrt_in_place_row,
        .default_value = FASTER_SQUARE_ROOTS_DEFAULT,
        .label = "Faster Square Roots (restart)",
        .tooltip = "The game's square roots run as one CPU instruction instead of a library call. Needs Faster Game CPU Code.\n"
                   "+ No more library calls for square roots, same results. - No sure gain in our game tests.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::SQRT_IN_PLACE,
        .is_enabled = game_code_on,
    });
    add_switch_row({
        .key = "FatigueMemo",
        .binding = &fatigue_memo_row,
        .default_value = FASTER_FATIGUE_LOOKUPS_DEFAULT,
        .label = "Faster Fatigue Lookups (restart)",
        .tooltip = "Remembers the game's fatigue lookups instead of searching again. Needs Faster Game CPU Code.\n"
                   "+ The lookups take less time, same results. - Uses a little more memory.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::FATIGUE_MEMO,
        .is_enabled = game_code_on,
    });
    add_switch_row({
        .key = "SoldierPool",
        .binding = &soldier_pool_row,
        .default_value = FASTER_SOLDIER_POOL_DEFAULT,
        .label = "Faster Soldier Pool (restart)",
        .tooltip = "Less waiting between cores while the game sets up soldiers. Needs Faster Game CPU Code.\n"
                   "+ A little higher fps in big battles with the other pools, same results. - Uses a little more memory.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::SOLDIER_POOL,
        .is_enabled = game_code_on,
    });
    add_switch_row({
        .key = "SceneryPool",
        .binding = &scenery_pool_row,
        .default_value = FASTER_SCENERY_POOL_DEFAULT,
        .label = "Faster Scenery Pool (restart)",
        .tooltip = "Faster setup of buildings, props and ground decals in battles. Needs Faster Game CPU Code.\n"
                   "+ A little higher fps in big battles with the other pools, same results. - Uses a little more memory.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::SCENERY_POOL,
        .is_enabled = game_code_on,
    });
    add_switch_row({
        .key = "VegetationPool",
        .binding = &vegetation_pool_row,
        .default_value = FASTER_VEGETATION_POOL_DEFAULT,
        .label = "Faster Vegetation Pool (restart)",
        .tooltip = "Faster tree and bush setup in battles. Needs Faster Game CPU Code.\n"
                   "+ A little higher fps in big battles with the other pools, same results. - Uses a little more memory.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::VEGETATION_POOL,
        .is_enabled = game_code_on,
    });
    add_switch_row({
        .key = "DetailPool",
        .binding = &detail_pool_row,
        .default_value = FASTER_DETAIL_POOL_DEFAULT,
        .label = "Faster Detail Pool (restart)",
        .tooltip = "Faster setup of ground dirt decals and far-away flat models in battles. Needs Faster Game CPU Code.\n"
                   "+ A little higher fps in big battles with the other pools, same results. - Uses a little more memory.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::DETAIL_POOL,
        .is_enabled = game_code_on,
    });
    // src: d_r1600_1208.md 6 (key, label, the tooltip's first line; default On as the plugin's).
    add_switch_row({
        .key = "ObjectListSort",
        .binding = &object_list_sort_row,
        .default_value = FASTER_SCENERY_LIST_SORT_DEFAULT,
        .label = "Faster Scenery List Sort (restart)",
        .tooltip = "Sorts the lists of buildings, props, trees, cloth and ground decals faster. Needs Faster Game CPU Code.\n"
                   "+ A little higher fps in big battles with the faster pools, same picture. - Uses a little more memory.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::OBJECT_LIST_SORT,
        .is_enabled = game_code_on,
    });
    add_switch_row({
        .key = "HasItemsOnce",
        .binding = &has_items_row,
        .default_value = FEWER_DRAW_LIST_WRITES_DEFAULT,
        .label = "Fewer Draw List Writes (restart)",
        .tooltip = "Marks a soldier draw list as filled once, not again for every soldier. Needs Faster Game CPU Code.\n"
                   "+ Built to cut waiting between cores, same results. - No sure gain in our game tests.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::HAS_ITEMS,
        .is_enabled = game_code_on,
    });
    add_switch_row({
        .key = "BillboardFlagAhead",
        .binding = &flag_ahead_row,
        .default_value = FASTER_BILLBOARD_COUNT_DEFAULT,
        .label = "Faster Billboard Count (restart)",
        .tooltip = "Loads the next billboards into the CPU's cache before the game counts them. Needs Faster Game CPU Code.\n"
                   "+ Built to save a little main-thread time, same results. - No sure gain in our game tests.",
        .plugin_row = PluginRow::GAME_CODE,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::FLAG_AHEAD,
        .is_enabled = game_code_on,
    });
    add_switch_row({
        .key = "SkipSpriteShadowBuilds",
        .binding = &sprite_shadow_build_row,
        .default_value = 0.f,
        .label = "Skip Sprite Shadow Builds (Experimental, restart)",
        .tooltip = "With ray-traced sun shadows: the game builds no sprite soldiers for its unused shadow map.\n"
                   "+ Less CPU work in big battles. - Not checked in game yet: a stale sprite soldier may show.",
        .plugin_row = PluginRow::SPRITE_SHADOWS,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::SPRITE_SHADOW_BUILD,
    });
    add_switch_row({
        .key = "ParallelNodeClears",
        .binding = &parallel_node_clears_row,
        .default_value = 1.f,
        .label = "Parallel Node Clears (restart)",
        .tooltip = "Clears the game's big scene lists on several cores.\n"
                   "+ A little less main-thread time. - More CPU threads busy; no faster battles or fps.",
        .plugin_row = PluginRow::NODE_CLEARS,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::PARALLEL_NODE_CLEARS,
    });
    add_switch_row({
        .key = "PackRows",
        .binding = &soldier_pack_row,
        .default_value = SOLDIER_PACK_DEFAULT,
        .label = "Soldier Pack on Several Cores (restart)",
        .tooltip = "Prepares soldier animations on several cores.\n"
                   "+ Less main-thread time in big battles, same picture. - More work for the other cores.",
        .plugin_row = PluginRow::BONE_FLUSH,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::SOLDIER_PACK,
    });
    add_switch_row({
        .key = "PackDrawnOnly",
        .binding = &pack_drawn_only_row,
        .default_value = PACK_DRAWN_ONLY_ROW_DEFAULT,
        .label = "Pack Only Drawn Soldiers (restart)",
        .tooltip = "The game also prepares soldiers for views it is not drawing right now. Skip them.\n"
                   "+ Higher fps in big battles, same picture. - Not measured in small battles.",
        .plugin_row = PluginRow::BONE_FLUSH,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::PACK_DRAWN_ONLY,
    });
    add_switch_row({
        .key = "PickingLists",
        .binding = &picking_lists_row,
        .default_value = PICKING_LISTS_ROW_DEFAULT,
        .label = "Skip Mouse Picking Lists (restart)",
        .tooltip = "The game keeps a second list of all soldiers for the mouse and never uses it. Skip it.\n"
                   "+ Same picture, less CPU work in big battles. - Not measured in the game yet.",
        .plugin_row = PluginRow::BONE_FLUSH,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::PICKING_LISTS,
    });
    // Greyed while Soldier Runs is on: its marks load the same data.
    add_switch_row({
        .key = "ListWarm",
        .binding = &list_warm_row,
        .default_value = 1.f,
        .label = "List Warm (restart)",
        .tooltip = "Loads soldier data early, before the game draws it.\n"
                   "+ Can cut CPU waiting in big battles. - Does nothing while Soldier Runs is on.",
        .plugin_row = PluginRow::LIST_WARM,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::LIST_WARM,
        .is_enabled = [] { return soldier_runs_row == 0.f || !GameCodeRowShown(PluginRow::SOLDIER_RUNS); },
    });
    add_switch_row({
        .key = "SoldierRuns",
        .binding = &soldier_runs_row,
        .default_value = SOLDIER_RUNS_ROW_DEFAULT,
        .label = "Soldier Runs (restart)",
        .tooltip = "Prepares soldier draws on several cores.\n"
                   "+ Less main-thread time in big battles, same picture. - A little more work for the other cores.",
        .plugin_row = PluginRow::SOLDIER_RUNS,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::SOLDIER_RUNS,
    });
    add_switch_row({
        .key = "EarlySoldierSort",
        .binding = &early_soldier_sort_row,
        .default_value = EARLY_SOLDIER_SORT_ROW_DEFAULT,
        .label = "Early Soldier Sort (restart)",
        .tooltip = "Starts sorting the soldiers earlier in the frame.\n"
                   "+ The main thread waits less in big battles, same picture. - Not measured in small battles.",
        .plugin_row = PluginRow::NODE_CLEARS,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::EARLY_SOLDIER_SORT,
    });
    // Greyed while Multithreaded Collisions is off: the prefetches run inside the split's tick.
    add_switch_row({
        .key = "ContactPrefetch",
        .binding = &contact_prefetch_row,
        .default_value = COLLISION_PREFETCH_DEFAULT,
        .label = "Collision Prefetch (restart)",
        .tooltip = "Loads collision data a moment early. Same results. Needs Multithreaded Collisions.\n"
                   "+ Can make large battles faster. - Its own gain is not measured yet.",
        .plugin_row = PluginRow::CONTACT_SPLIT,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::CONTACT_PREFETCH,
        .is_enabled = [] { return multithreaded_collisions_row != 0.f; },
    });
    // Greyed while Effects on All Cores is off (both) or On (the second: only Automatic decides).
    add_switch_row({
        .key = "ParticleAddWithoutLock",
        .binding = &particle_add_row,
        .default_value = PARTICLE_ADD_ROW_DEFAULT,
        .label = "Faster New Particles (restart)",
        .tooltip = "CPU cores no longer wait for each other to add particles. Needs Effects on All Cores.\n"
                   "+ Less effect work in fires with arrow volleys, together with Effects by Kind.\n"
                   "- Small effect details can change.",
        .plugin_row = PluginRow::PARALLEL_EFFECTS,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::PARTICLE_ADD,
        .is_enabled = [] { return effects_on_all_cores_row != 0.f; },
    });
    add_switch_row({
        .key = "EffectKindLimit",
        .binding = &effect_types_row,
        .default_value = EFFECT_TYPES_ROW_DEFAULT,
        .label = "Effects by Kind (restart)",
        .tooltip = "Uses all CPU cores only for kinds of effects with many copies at once. Needs Effects on All Cores: Automatic.\n"
                   "+ Less effect work in fires with arrow volleys, together with Faster New Particles.\n"
                   "- More CPU threads busy.",
        .plugin_row = PluginRow::PARALLEL_EFFECTS,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::EFFECT_TYPES,
        .is_enabled = [] { return effects_on_all_cores_row == 1.f; },
    });
    // The 32-bit row's key (hidden there, not built here): one key, this row.
    add_switch_row({
        .key = "CachedParticleCount",
        .binding = &particle_count_row,
        .default_value = PARTICLE_COUNT_ROW_DEFAULT,
        .label = "Cached Particle Count (restart)",
        .tooltip = "Counts effect particles on another CPU thread. Same picture.\n"
                   "+ Less main-thread time in big battles. - Uses one more thread.",
        .plugin_row = PluginRow::PARTICLE_SUM,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::CACHED_PARTICLE_COUNT,
    });
    add_switch_row({
        .key = "UnitCopy",
        .binding = &unit_copy_row,
        .default_value = 0.f,
        .label = "Faster Unit Data Copy (restart)",
        .tooltip = "Copies unit draw data with faster code. Same picture.\n"
                   "+ Built to cut CPU time in big battles. - No gain in our tests; slightly slower in one.",
        .plugin_row = PluginRow::UNIT_COPY,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::UNIT_COPY,
    });
    add_switch_row({
        .key = "FormationSort",
        .binding = &formation_sort_row,
        .default_value = FORMATION_SORT_ROW_DEFAULT,
        .label = "Faster Formation Sorting (restart)",
        .tooltip = "Finds each soldier's place in the formation faster. Same places.\n"
                   "+ Big battles keep up their speed better. - No fps gain of its own measured.",
        .plugin_row = PluginRow::FORMATION_SORT,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::FORMATION_SORT,
    });
    add_switch_row({
        .key = "StepPiecesFirst",
        .binding = &step_pieces_row,
        .default_value = STEP_PIECES_ROW_DEFAULT,
        .label = "Battle Step First (restart)",
        .tooltip = "Runs the battle's own work before drawing work that waits in line. Same battle results.\n"
                   "+ A battle step ends sooner in big battles. - A few frames a second can take slightly longer.",
        .plugin_row = PluginRow::STEP_PIECES_FIRST,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::STEP_PIECES_FIRST,
    });
    add_switch_row({
        .key = "SoundGuard",
        .binding = &sound_guard_row,
        .default_value = 1.f,
        .label = "Sound Guard (restart)",
        .tooltip = "Stops a crash when a huge battle runs out of sound memory.\n"
                   "+ No crash. - The sound that does not fit stays silent.",
        .plugin_row = PluginRow::SOUND_GUARD,
        .restart_switch = twattila::attila64_plugin_link::RestartSwitch::SOUND_GUARD,
    });
    // Loader Frame Cap and its restart note, after the game code rows (restart-only: a v2 plugin reads it at the next
    // start).
    const auto loader_frame_cap_shown = [] {
      return PLUGIN_READY_FORCED
             || (twattila::attila64_plugin_link::Result() == twattila::attila64_plugin_link::Found::READY
                 && twattila::attila64_plugin_link::BlockV2());
    };
    cpu_rows.insert(cpu_rows.end(),
                    {
                        new renodx::utils::settings::Setting{
                            .key = "LoaderFrameCap",
                            .binding = &loader_frame_cap_row,
                            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                            .default_value = 0.f,
                            .label = "Loader Frame Cap (restart)",
                            .section = CPU_SECTION,
                            .tooltip = "The 64-bit loader's own 240 fps cap. Off: use V-Sync or Frame Rate Limit (Graphics 1 of 2).\n"
                                       "+ Menus and light scenes stay at 240 fps or below (less heat). - No fps above 240.",
                            .labels = {"Off", "On"},
                            .is_visible = loader_frame_cap_shown,
                        },
                        new renodx::utils::settings::Setting{
                            .value_type = renodx::utils::settings::SettingValueType::TEXT,
                            .label = RESTART_NOW,
                            .section = CPU_SECTION,
                            .tint = RESTART_TINT,
                            .is_visible = [loader_frame_cap_shown] {
                              return loader_frame_cap_shown() && twattila::attila64_plugin_link::SolFrameCapPending();
                            },
                        },
                    });
    // The Engine Performance Fix's heapfix.ini and Sol's settings.txt (C8 plan 8; semi-automatic, ATN 11-27): one
    // custom row per file draws its rows (start_files.hpp), as the file is now: the file's other keys are known only
    // once it is read. A row writes its file only on a player's change (the add-on itself writes only FrameBridge's Off
    // beside this mod's helper, at the first present); its owner reads it at the next start, so each row whose reading
    // differs from this start's has the restart note.
    constexpr const char* FIX_SECTION = "Engine Performance Fix (heapfix.ini, restart the game)";
    constexpr const char* START_WINDOW_SECTION = "64-bit Attila Start Window (settings.txt, restart the game)";
    const auto draw_start_file = [](bool fix) {
      namespace start_files = twattila::start_files;
      const std::unique_lock lock(start_files_state.mutex);
      StartFileRows& rows = start_files_state.rows;
      if (rows.exe_dir.empty()) return;
      const auto read_now = [&rows] {
        rows.settings_now = start_files::StartWindowRows(rows.exe_dir, rows.loader_version, rows.fix_installed,
                                                         twattila::dlaa_bridge::HelperInstalled());
        rows.fix_now = start_files::FixRows(rows.exe_dir / L"heapfix.ini");
        std::error_code error;
        rows.fix_file_found = std::filesystem::exists(rows.exe_dir / L"heapfix.ini", error);
      };
      // The page opened (no row drawn last ImGui frame, or the overlay was closed: ImGui's frames stop then): the
      // files again.
      const int frame = ImGui::GetFrameCount();
      const auto now_time = std::chrono::steady_clock::now();
      if ((frame != rows.drawn_frame && frame != rows.drawn_frame + 1)
          || now_time - rows.drawn_at > std::chrono::milliseconds(500)) {
        rows.unsaved_key.clear();
        read_now();
      }
      rows.drawn_frame = frame;
      rows.drawn_at = now_time;
      std::vector<start_files::FileRow>& now = (fix ? rows.fix_now : rows.settings_now);
      const std::vector<start_files::FileRow>& applied = (fix ? rows.fix_applied : rows.settings_applied);
      const char* file_name = (fix ? "heapfix.ini" : "settings.txt");
      if (fix && !rows.fix_file_found) {
        ImGui::TextWrapped("Start the game once with the Engine Performance Fix to make its settings file.");
      }
      bool attempted = false;
      for (start_files::FileRow& row : now) {
        ImGui::PushID(&row);
        // FrameBridge's upscaling on beside this mod's DLSS and frame generation (design 2.5): Off only.
        if (row.off_only) {
          ImGui::PushStyleColor(ImGuiCol_Text,
                                renodx::utils::settings::ImVec4FromHex(twattila::graphics_page::WARNING_TINT));
        }
        ImGui::BeginDisabled(!row.editable);
        if (row.value < 0) {
          ImGui::LabelText(row.label.c_str(), "%s", (row.text.has_value() ? row.text->c_str() : "default"));
        } else if (row.choices.empty()) {
          ImGui::SliderInt(row.label.c_str(), &row.value, 1, start_files::FIX_COUNT_MAX, "%d",
                           ImGuiSliderFlags_AlwaysClamp);
        } else {
          ImGui::SliderInt(row.label.c_str(), &row.value, 0, static_cast<int>(row.choices.size()) - 1,
                           row.choices[row.value].label, ImGuiSliderFlags_NoInput);
        }
        if (!row.tooltip.empty()) {
          ImGui::SetItemTooltip("%s", row.tooltip.c_str());
        }
        const bool edited = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::EndDisabled();
        if (row.off_only) {
          ImGui::TextWrapped(
              "FrameBridge upscaling is on: it clashes with this mod's DLSS and frame generation. Set it to Off.");
          ImGui::PopStyleColor();
        }
        if (edited && row.editable) {
          const start_files::WriteResult result =
              start_files::Write(rows.exe_dir / file_name,
                                 (fix ? start_files::FileKind::HEAPFIX_INI : start_files::FileKind::SETTINGS_TXT), row);
          if (result == start_files::WriteResult::WRITTEN) {
            renodx::utils::log::i(std::format(
                "[Total War] 64-bit Attila: CPU page: {} written in {} (used from the next start)", row.key, file_name));
          }
          if (result != start_files::WriteResult::FAILED) {
            rows.unsaved_key.clear();
          } else {
            renodx::utils::log::w(std::format("[Total War] 64-bit Attila: CPU page: could not write {} in {}{}", row.key,
                                              file_name,
                                              (fix ? std::format(" (error {})", GetLastError()) : std::string())));
            rows.unsaved_fix = fix;
            rows.unsaved_section = row.section;
            rows.unsaved_key = row.key;
          }
          attempted = true;
        }
        if (fix == rows.unsaved_fix && row.key == rows.unsaved_key && row.section == rows.unsaved_section) {
          ImGui::PushStyleColor(ImGuiCol_Text, renodx::utils::settings::ImVec4FromHex(RESTART_TINT));
          ImGui::TextWrapped("Could not save: %s is in use or read-only.", file_name);
          ImGui::PopStyleColor();
        }
        if (const auto start = std::ranges::find_if(applied, [&row](const start_files::FileRow& candidate) {
              return candidate.section == row.section && candidate.key == row.key;
            });
            start != applied.end() && !row.ReadsAs(*start)) {
          ImGui::PushStyleColor(ImGuiCol_Text, renodx::utils::settings::ImVec4FromHex(RESTART_TINT));
          ImGui::TextWrapped("%s", RESTART_NOW);
          ImGui::PopStyleColor();
        }
        ImGui::PopID();
      }
      // After the loop (the rows drawn this frame stay valid while it runs): the file as the write left it, written or
      // not.
      if (attempted) {
        read_now();
      }
    };
    cpu_rows.insert(cpu_rows.end(),
                    {
                        new renodx::utils::settings::Setting{
                            .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
                            .label = "heapfix.ini rows",
                            .section = FIX_SECTION,
                            .on_draw = [draw_start_file] {
                              draw_start_file(true);
                              return false;
                            },
                            .is_visible = [] {
                              const std::shared_lock lock(start_files_state.mutex);
                              return start_files_state.rows.fix_installed;
                            },
                        },
                        new renodx::utils::settings::Setting{
                            .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
                            .label = "settings.txt rows",
                            .section = START_WINDOW_SECTION,
                            .on_draw = [draw_start_file] {
                              draw_start_file(false);
                              return false;
                            },
                            .is_visible = [] {
                              const std::shared_lock lock(start_files_state.mutex);
                              return !start_files_state.rows.exe_dir.empty();
                            },
                        },
                    });
    settings.insert(std::ranges::find(settings, "About", &renodx::utils::settings::Setting::section), cpu_rows.begin(),
                    cpu_rows.end());
    renodx::utils::settings::section_tints.emplace_back(CPU_SECTION, 0xF0E68Cu);
    renodx::utils::settings::section_tints.emplace_back(FIX_SECTION, 0x9ACD32u);
    renodx::utils::settings::section_tints.emplace_back(START_WINDOW_SECTION, 0x87CEEBu);
    (*std::ranges::find(settings, "SettingsMode", &renodx::utils::settings::Setting::key))->labels.push_back("CPU");
    // The other pages as on 32-bit, then the CPU page's rows (its three sections) on page 3 (AssignPages' wrap for a
    // page of its own).
    std::vector<renodx::utils::settings::Setting*> paged_rows;
    std::ranges::copy_if(settings, std::back_inserter(paged_rows),
                         [&cpu_rows](const renodx::utils::settings::Setting* setting) {
                           return std::ranges::find(cpu_rows, setting) == cpu_rows.end();
                         });
    twattila::feature_settings::AssignPages(&paged_rows, &current_settings_mode, engine_sections, twattila::graphics_page::Sections());
    for (auto* setting : cpu_rows) {
      setting->is_visible = [mode = &current_settings_mode, shown = setting->is_visible] {
        return static_cast<int>(*mode) == 3 && (shown == nullptr || shown());
      };
    }
  } else {
    twattila::feature_settings::AssignPages(&settings, &current_settings_mode, engine_sections, twattila::graphics_page::Sections());
  }

  configured = true;
}

bool AttachAddon() {
  if (attached) return true;
  twattila::pass_timing::Install("attila");
  if constexpr (ATTILA64) {
    if (twattila::pass_dump::internal::enabled.load()) {
      for (const uint32_t shader_hash : EXPOSURE_DUMP_SHADERS) {
        renodx::utils::command_action::Register(OnExposureDumpDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
      }
    }
    // A dump of every draw looks before the motion's own callback puts the game's bindings back.
    twattila::pass_dump::internal::restore_game_state = twattila::object_motion::internal::RestoreBindings;
    twattila::pass_dump::internal::game_shaders = [](reshade::api::command_list* cmd_list) {
      using enum reshade::api::pipeline_stage;
      return std::format(R"("vs":"0x{:08X}","ps":"0x{:08X}","cs":"0x{:08X}")", renodx::utils::state::GetCurrentShaderHash(cmd_list, vertex_shader),
                         renodx::utils::state::GetCurrentShaderHash(cmd_list, pixel_shader),
                         renodx::utils::state::GetCurrentShaderHash(cmd_list, compute_shader));
    };
    twattila::pass_dump::internal::constant_frame_rate = [](uint32_t frames_per_second) {
      // The frame update's own read of it ("mov ecx, [rip + 0x46A3557]", "test ecx, ecx") tells the game's build.
      constexpr uintptr_t READ_AT = 0x570773;
      constexpr std::array<uint8_t, 8> READ = {0x8B, 0x0D, 0x57, 0x35, 0x6A, 0x04, 0x85, 0xC9};
      constexpr uintptr_t FRAME_RATE = 0x4C13CD0;
      constexpr DWORD READABLE = PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE;
      MEMORY_BASIC_INFORMATION code = {};
      MEMORY_BASIC_INFORMATION data = {};
      if (VirtualQuery(reinterpret_cast<const void*>(READ_AT), &code, sizeof(code)) == 0 || code.State != MEM_COMMIT || (code.Protect & READABLE) == 0
          || std::memcmp(reinterpret_cast<const void*>(READ_AT), READ.data(), READ.size()) != 0
          || VirtualQuery(reinterpret_cast<const void*>(FRAME_RATE), &data, sizeof(data)) == 0 || data.State != MEM_COMMIT
          || (data.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE)) == 0) {
        return false;
      }
      InterlockedExchange(reinterpret_cast<volatile LONG*>(FRAME_RATE), static_cast<LONG>(frames_per_second));
      return true;
    };
    twattila::forward_census::Install(LIGHT_BOUNCE_DRAWS);
  }

  // Failed native-hook removal can retain this DLL across host unload/reload.
  graphics_found = false;
  graphics_hooks_installed = false;

  ConfigureAddon();

  if constexpr (ATTILA64) {
    // Who loaded the add-on: the exe's name and its version resource (kernel32 only). Nothing is read at the game's
    // range here: the loader reserves it no-access until its game thread maps the game (the first present reads it).
    std::array<wchar_t, MAX_PATH> exe_path = {};
    GetModuleFileNameW(nullptr, exe_path.data(), static_cast<DWORD>(exe_path.size()));
    std::wstring_view exe_file(exe_path.data());
    exe_file.remove_prefix(std::min(exe_file.size(), exe_file.find_last_of(L"\\/") + 1));
    std::string exe_name(WideCharToMultiByte(CP_UTF8, 0, exe_file.data(), static_cast<int>(exe_file.size()), nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, exe_file.data(), static_cast<int>(exe_file.size()), exe_name.data(), static_cast<int>(exe_name.size()),
                        nullptr, nullptr);
    const bool port_exe = CompareStringOrdinal(exe_file.data(), static_cast<int>(exe_file.size()), L"attila64.exe", -1, TRUE) == CSTR_EQUAL;
    std::string version = "unknown";
    bool port_product = false;
    // RT_VERSION is 16 (its macro is the ANSI form in this build).
    if (HRSRC info = FindResourceW(nullptr, MAKEINTRESOURCEW(VS_VERSION_INFO), MAKEINTRESOURCEW(16)); info != nullptr) {
      const auto* bytes = static_cast<const std::byte*>(LockResource(LoadResource(nullptr, info)));
      const size_t size = SizeofResource(nullptr, info);
      // VS_FIXEDFILEINFO is DWORD-aligned and starts with its signature; ProductName's value is UTF-16 text.
      for (size_t at = 0; bytes != nullptr && at + sizeof(VS_FIXEDFILEINFO) <= size; at += 4) {
        VS_FIXEDFILEINFO fixed;
        std::memcpy(&fixed, bytes + at, sizeof(fixed));
        if (fixed.dwSignature != VS_FFI_SIGNATURE) continue;
        version = std::format("{}.{}.{}.{}", HIWORD(fixed.dwFileVersionMS), LOWORD(fixed.dwFileVersionMS), HIWORD(fixed.dwFileVersionLS),
                              LOWORD(fixed.dwFileVersionLS));
        break;
      }
      port_product = (bytes != nullptr && std::wstring_view(reinterpret_cast<const wchar_t*>(bytes), size / sizeof(wchar_t)).find(L"64-bit Attila") != std::wstring_view::npos);
    }
    renodx::utils::log::i("[Total War] 64-bit Attila: ", exe_name, ", loader ", version);
    if (!port_exe || !port_product) {
      renodx::utils::log::w("[Total War] 64-bit Attila: not the port's exe or product name (", exe_name,
                            "): the add-on runs as on the port");
    }
    // The port's other renderers: their swap chains and shaders are left alone. Before swapchain::Use and shader::Use read it.
    renodx::mods::swapchain::ignored_device_apis = {reshade::api::device_api::d3d9, reshade::api::device_api::d3d10,
                                                    reshade::api::device_api::d3d12, reshade::api::device_api::opengl,
                                                    reshade::api::device_api::vulkan};
    renodx::mods::shader::ignored_device_apis = renodx::mods::swapchain::ignored_device_apis;
    // What fades is Ray Reconstruction's surface where it is drawn.
    twattila::anti_aliasing::surface_guides_shader = __aa_rr_surface_guides;
    twattila::anti_aliasing::depth_change_shader = __aa_dlaa_prepare_depth;
  }

  twattila::device_loss::Install();
  if constexpr (!ATTILA64) {
    // The game's constant buffers are known from their creation on (the row may come on later).
    twattila::buffer_pool::Use();
  }
  reshade::register_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::register_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::register_event<reshade::addon_event::present>(OnPresent);
#if defined(RENODX_TW_TRACED_GI_FORM)
  twattila::light_bounce::InstallRunEnds();  // before swapchain::Use: its resource upgrade makes the game's copies itself
#endif
  if constexpr (ATTILA64) {
    // Before swapchain::Use's resource upgrade registers its copy_resource: the clone is on when it copies.
    reshade::register_event<reshade::addon_event::copy_resource>(OnCopyPresentPicture);
    // And the late light is in what it copies.
    reshade::register_event<reshade::addon_event::copy_resource>(OnLateLightCopy);
    reshade::register_event<reshade::addon_event::destroy_resource>(OnDestroyPresentPicture);
    reshade::register_event<reshade::addon_event::update_texture_region>(OnUpdateOverlay);
  }
  // A bench's live env keys bump the pool's env generation; its mt_trace key opens one pool trace window.
  twattila::test_hooks::Install(&settings, true, "[Total War]",
                                {.env_changed = [] { return worker_env_generation.fetch_add(1, std::memory_order_relaxed) + 1; },
                                 .arm_trace = twattila::worker_pool::ArmTrace});
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::light_bounce::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::screen_space_shadows::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::smoke_map::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::ao_pass::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::ao_at_sun::OnDestroyDevice);
  // Its own handler of a device's end comes before the anti-aliasing's.
  std::optional<twattila::soldier_motion::GeometryNumbers> soldiers;
  if constexpr (ATTILA64) {
    soldiers = twattila::soldier_host::Install(
        {.lists = __soldier_lists, .past = __soldier_past, .corners = __soldier_corners, .pixels = __soldier_pixels, .pixels_depth = __soldier_pixels_depth},
        {.check_vertex_shader = __soldier_check_vs, .check_pixel_shader = __soldier_check, .check_parts_pixel_shader = __soldier_check_parts});
  }
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::anti_aliasing::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::nis_sharpen::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::scene_exposure::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::bloom_every_pixel::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::rt_scene::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::ssr_hiz::OnDestroyDevice);
#if defined(RENODX_TW_TRACED_GI_FORM)
  twattila::battle_fog::Install(twattila::rt_scene::FOG_SHADERS, __rt_fog_numbers);
  twattila::ssr_nvidia::Install();
#endif
  if constexpr (ATTILA64) {
    twattila::ssr_hiz::hit_distance_shader = __ssr_rr_hits;
    twattila::ssr_hiz::resolve_shader = __ssr_resolve_scene_pixel;
    twattila::anti_aliasing::late_guides_shader = __aa_rr_late_guides;
    twattila::anti_aliasing::last_guides_shader = __aa_rr_guides_last;
  }
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::grass_fade::OnDestroyDevice);
  if constexpr (ATTILA64) {
    reshade::register_event<reshade::addon_event::destroy_device>(twattila::fog_layers::OnDestroyDevice);
  }

  // Rows saved at an old default (a preset saves every row, hidden ones too), each cleared once. 1 (before v149): NRD when
  // Ray Reconstruction is off, the banners' light and colour on. 2 (the render_mt defaults): the rows whose default changed
  // and the rows hidden now (a value saved earlier would stay on unseen). The 64-bit port has its own key,
  // Attila64SettingsRevision (32-bit never reads it): 1, the 64-bit port's first revision, Fewer Constant Uploads, on there
  // by default. 2, the 11-28 batch's defaults: Effects on All Cores Automatic, Keep Render Core Free on. 3, Building
  // Model Detail Distance's start value copied from Grass Detail Distance (below). 4, Soldier Part Detail Distance's from
  // Model Detail Distance (below). 5, Skip the Game's Shadow Map Work on (after 3 / 4: ClearSavedRows raises the
  // revision they test). 6, Faster Fatigue Lookups on. 7, Battle Hand-over on (no player could set it before: its row
  // was hidden, then greyed reading Off, so a saved Off is the old default's). 8, Denoise Before Tone Mapping On (its row
  // hidden). 9, Rarer Objects in the Rays On. 10, Back-Face Rejection on, by the planes (its line after 9's: ClearSavedRows
  // raises the revision it tests). 13, NVIDIA's forms as defaults (11 and 12 were never used). 14, Torch and Fire Shadow Softness
  // saved at its old default, 0.25 m: 0.04 since; any other value is a choice and stays. 17, Torch Light in Path-Traced GI on (15
  // and 16 were never used). 18 is gone (ReflectionOcclusionRevision clears its key). 19, Torch Light at Real. 21, Far Trees in Ray Tracing
  // (its line; 20 is another branch's and comes into a build before it or with it, or it never runs where 21 has).
  // A later port default change takes the next number, its line after the last one's: a lower number
  // after a higher one never runs. The battle rows measured in the game (R-1542) count under a key of
  // their own, BattleRowsRevision, by the same rule: 1, the first three on; 2, Soldier Pack on Several Cores, Early Soldier Sort
  // and Faster Soldier Part Copy on.
  twattila::graphics_page::ClearSavedRows(1, {"RayTracingDenoiser", "ScreenSpaceShadowsBannerLight", "ScreenSpaceShadowsColoured"});
  twattila::graphics_page::ClearSavedRows(2, {"DrawRecordingStage", "DrawRecordingDepthA", "DrawRecordingColourA", "DrawRecordingDepthB",
                                              "DrawRecordingColourB", "DrawRecordingFamilies", "AnimationRowsWorkers", "ParallelInstanceFill",
                                              "FillWithDrawRecording", "ParallelEffectSpawns", "CachedParticleCount"});
  // Water Caustics saved at its old default (1, the RT / PT presets' too), under a revision of its own: 0.5 since. Any
  // other saved value is a choice and stays.
  twattila::graphics_page::ClearSavedRows(1, {"WaterCaustics"}, "WaterCausticsRevision", [](const std::string& preset) {
    float saved = 0.f;
    return reshade::get_config_value(nullptr, preset.c_str(), "WaterCaustics", saved) && saved != 1.f;
  });
  // 2, with the light through the game's own waves: a saved 0.5, the tile's default, becomes 1, the light as it is.
  if constexpr (ATTILA64) {
    twattila::graphics_page::ClearSavedRows(2, {"WaterCaustics"}, "WaterCausticsRevision", [](const std::string& preset) {
      float saved = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), "WaterCaustics", saved) && saved != 0.5f;
    });
  }
  if constexpr (ATTILA64) {
    twattila::graphics_page::ClearSavedRows(1, {"FewerConstantUploads"}, "Attila64SettingsRevision");
    twattila::graphics_page::ClearSavedRows(2, {"EffectsOnAllCores", "KeepRenderCoreFree"}, "Attila64SettingsRevision");
    // 3, Building Model Detail Distance (pkgb 4.5, B2): the buildings' LODs followed Grass Detail Distance until now, so
    // a preset's saved Grass Detail Distance is copied into the new row once (a value saved for the row itself stays):
    // nobody's picture changes on update. 4, Soldier Part Detail Distance the same way from Model Detail Distance.
    const std::string& global = renodx::utils::settings::global_name;
    if (int saved = 0;
        !reshade::get_config_value(nullptr, global.c_str(), "Attila64SettingsRevision", saved) || saved < 4) {
      for (const auto& [revision, source_key, row_key] : {
               std::tuple{3, "GraphicsGrassDistance", "GraphicsBuildingModelDetail"},
               std::tuple{4, "GraphicsObjectDetail", "GraphicsSoldierPartDetail"},
           }) {
        if (saved >= revision) continue;
        for (const char* suffix : {"-preset1", "-preset2", "-preset3"}) {
          const std::string preset = global + suffix;
          std::array<char, 32> source = {};
          size_t source_size = source.size();
          size_t row_size = 0;
          if (reshade::get_config_value(nullptr, preset.c_str(), source_key, source.data(), &source_size)
              && !reshade::get_config_value(nullptr, preset.c_str(), row_key, nullptr, &row_size)) {
            reshade::set_config_value(nullptr, preset.c_str(), row_key, static_cast<const char*>(source.data()));
          }
        }
      }
      reshade::set_config_value(nullptr, global.c_str(), "Attila64SettingsRevision", 4);
    }
    twattila::graphics_page::ClearSavedRows(5, {"RayTracedSkipShadowPass"}, "Attila64SettingsRevision");
    twattila::graphics_page::ClearSavedRows(6, {"FatigueMemo"}, "Attila64SettingsRevision");
    twattila::graphics_page::ClearSavedRows(7, {"BattleHandOver"}, "Attila64SettingsRevision");
    twattila::graphics_page::ClearSavedRows(8, {"RayReconstructionBeforeToneMap"}, "Attila64SettingsRevision");
    twattila::graphics_page::ClearSavedRows(9, {"RayTracedUntracedCasters"}, "Attila64SettingsRevision");
    twattila::graphics_page::ClearSavedRows(10, {"light_bounce_backface"}, "Attila64SettingsRevision");
    // 13, NVIDIA's forms as defaults: a row saved at its old default, or at the old RT / PT preset's value, follows the new
    // one. Any other saved value is a choice and stays.
    if (int saved = 0;
        !reshade::get_config_value(nullptr, global.c_str(), "Attila64SettingsRevision", saved) || saved < 13) {
      for (const char* suffix : {"-preset1", "-preset2", "-preset3"}) {
        const std::string preset = global + suffix;
        // A key an older version never wrote stands at the old default.
        const auto at_old = [&preset](const char* key, float old_value) {
          float value = old_value;
          reshade::get_config_value(nullptr, preset.c_str(), key, value);
          return value == old_value;
        };
        for (const auto& [key, old_value] : {std::pair{"RayTracedSharc", 0.f}, std::pair{"RayTracedSharcDetail", 0.f},
                                             std::pair{"RayTracedLightBounceRays", 4.f}}) {
          if (at_old(key, old_value)) {
            reshade::set_config_value(nullptr, preset.c_str(), key, static_cast<const char*>(nullptr));
          }
        }
        // The rays and the size are one choice: both fall or both stay, and a missing half of a kept pair is written down.
        const bool old_rays = at_old("RayTracedAORays", 2.f);
        const bool old_size = at_old("RayTracedAOQuarter", 0.f);
        if (old_rays && old_size) {
          for (const char* key : {"RayTracedAORays", "RayTracedAOQuarter"}) {
            reshade::set_config_value(nullptr, preset.c_str(), key, static_cast<const char*>(nullptr));
          }
        } else if (old_rays) {
          reshade::set_config_value(nullptr, preset.c_str(), "RayTracedAORays", 2);
        } else if (old_size) {
          reshade::set_config_value(nullptr, preset.c_str(), "RayTracedAOQuarter", 0);
        }
      }
      reshade::set_config_value(nullptr, global.c_str(), "Attila64SettingsRevision", 13);
    }
    twattila::graphics_page::ClearSavedRows(14, {"RayTracedLightSoftness"}, "Attila64SettingsRevision", [](const std::string& preset) {
      float saved = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedLightSoftness", saved) && saved != 0.25f;
    });
    // A saved Off is the old default's: the presets write every row, so nobody's own choice can be told from it.
    twattila::graphics_page::ClearSavedRows(17, {"RayTracedPathTorchLight"}, "Attila64SettingsRevision", [](const std::string& preset) {
      float saved = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedPathTorchLight", saved) && saved != 0.f;
    });
    // A saved Game's Look is the old default's, as 17's. (18 stood here: Ray-Traced Specular Occlusion, now ReflectionOcclusionRevision.)
    twattila::graphics_page::ClearSavedRows(19, {"RayTracedTorchLight"}, "Attila64SettingsRevision", [](const std::string& preset) {
      float saved = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedTorchLight", saved) && saved != 1.f;
    });
    // Light Through Leaves was a hidden Off / On that nothing read: whatever is saved is no choice of the player's.
    twattila::graphics_page::ClearSavedRows(1, {"RayTracedLeafLight"}, "LeafLightRevision");
    // On by default since NVIDIA's torch light runs on every card: a saved Off is the old default's.
    twattila::graphics_page::ClearSavedRows(1, {"RayTracedTorchDi"}, "TorchLightRevision", [](const std::string& preset) {
      float saved = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedTorchDi", saved) && saved != 0.f;
    });
    // The reflections' occlusion has no setting any more: nothing reads what either row saved.
    twattila::graphics_page::ClearSavedRows(1, {"RayTracedSpecularOcclusion", "PathTracedReflectionOcclusion"}, "ReflectionOcclusionRevision");
    // 21, Far Tree Shadows became Far Trees in Ray Tracing: a saved On is no choice between Sun Only and Every Ray, a saved Off stays.
    twattila::graphics_page::ClearSavedRows(21, {"RayTracedFarTreeShadows"}, "Attila64SettingsRevision", [](const std::string& preset) {
      float saved = 1.f;
      return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedFarTreeShadows", saved) && saved == 0.f;
    });
    // On by default since they were measured in the game (R-1542): a saved Off is the old default's, cleared once under a
    // revision of its own (no other row's to wait for).
    twattila::graphics_page::ClearSavedRows(1, {"SoldiersAhead", "CachedParticleCount", "StepPiecesFirst"}, "BattleRowsRevision");
    twattila::graphics_page::ClearSavedRows(2, {"PackRows", "EarlySoldierSort", "PartCopyWide"}, "BattleRowsRevision");
    // Reflection Rays at AMD's own default, Quarter: a saved Every Pixel is the old default's, cleared once under a revision of its own.
    twattila::graphics_page::ClearSavedRows(1, {"ssr_rays"}, "ReflectionRaysRevision", [](const std::string& preset) {
      float saved = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), "ssr_rays", saved) && saved != 0.f;
    });
  }

  twattila::display_peak::LoadOwner();
  renodx::utils::settings::Use(DLL_PROCESS_ATTACH, &settings, nullptr, [] {
    twattila::display_peak::OnPresetChanged();
    twattila::graphics_page::level_state.rule_due = true;
  });
  twattila::reshade_addons::TurnOffOnce();

  if (!exit_job_drain_on) {
    renodx::utils::log::i("[Total War] Exit Job Drain: off (RENODX_TW_EXIT_DRAIN=0)");
  }
  if (game_cpus_env) {
    renodx::utils::log::i(std::format("[Total War] CPUs for the game: {} from RENODX_TW_GAME_CPUS (bench only).", *game_cpus_env));
  } else if (GetEnvironmentVariableA("RENODX_TW_GAME_CPUS", nullptr, 0) != 0) {
    renodx::utils::log::w("[Total War] RENODX_TW_GAME_CPUS does not parse; ignored.");
  }

  if constexpr (ATTILA64) {
    // The port writes no at-start test (the plugin reads the audio values at its init). A ReShade.ini carried over from
    // the 32-bit game may still list the add-on in [ADDON] LoadFromDllMain: said at the attach, left as it is.
    std::array<char, 4096> listed = {};
    size_t listed_size = listed.size();
    if (reshade::get_config_value(nullptr, "ADDON", "LoadFromDllMain", listed.data(), &listed_size)) {
      std::array<wchar_t, MAX_PATH> addon_path = {};
      GetModuleFileNameW(addon_module_handle, addon_path.data(), static_cast<DWORD>(addon_path.size()));
      const std::string addon_file = renodx::utils::path::ToUtf8(std::filesystem::path(addon_path.data()).filename());
      for (size_t offset = 0; offset < listed_size && listed[offset] != '\0'; offset += std::strlen(listed.data() + offset) + 1) {
        if (addon_file != listed.data() + offset) continue;
        renodx::utils::log::i("[Total War] 64-bit Attila: ReShade.ini [ADDON] LoadFromDllMain lists this add-on (from the "
                              "32-bit game): left as it is; not used on 64-bit");
        break;
      }
    }
  } else {
    // The at-start tests (audio memory, read once as the game's audio starts): written as soon as the game has set its
    // own values, on a thread of their own (the addon may load before the game's code runs: SyncEarlyLoad). Up to a
    // minute.
    SyncEarlyLoad();
    twattila::engine_tests::StartAtStart(L"empire.retail.dll", &engine_tests, &at_start_done, &at_start_stop);
  }

  renodx::mods::swapchain::Use(DLL_PROCESS_ATTACH, &shader_injection);
#if !defined(_WIN64)
  // After swapchain::Use's present callback: the address space's chain after its fake fullscreen's apply.
  reshade::register_event<reshade::addon_event::present>(twattila::rt_scene::OnPresentAddressSpace);
#endif

  if constexpr (ATTILA64) {
    // The first of all patches of the game's shaders and of all hooks at their draws: the others stand on it, and the second draws they make have
    // the strength too.
    twattila::fog_layers::Install();
  }
  // Before every other hook of the sun draws, and before the replacements (ao_at_sun.hpp Install).
  twattila::ao_at_sun::Install({.game_passes = GAME_AO_PASSES, .pass = &AO_AT_SUN_DRAW}, LIGHT_BOUNCE_DRAWS);
  renodx::mods::shader::Use(DLL_PROCESS_ATTACH, custom_shaders, &shader_injection);
  twattila::draw_dispatch::Use(DLL_PROCESS_ATTACH);
  if constexpr (ATTILA64) {
    // The terrain virtual texture's page touch (virtualtexture ps30_page_touch 0FB73442; no trace drew it) builds its NDC
    // from (SV_Position + c28.x) x cbPageTouch.g_page_touch_constants.xy, 1 / its target: patched as the camera's target
    // size, below 100% its page requests from the right world positions (test/tw_vt_page_touch).
    // 64-bit only: the 32-bit add-on is frozen.
    twattila::view_share::SetTargetSizes(std::array<const char*, 1>{"g_page_touch_constants"});
  }
  for (const uint32_t shader_hash : GRASS_VERTEX_SHADERS) {
    renodx::utils::command_action::Register(
        OnGrassDumpDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  if constexpr (ATTILA64) {
    // Before every hook that reads a grass draw after it (the rays' capture, the motion's redraw): they find the game's own draw again.
    twattila::grass_once::Install(GRASS_VERTEX_SHADERS, GRASS_FADE_SHADERS, &faster_grass_row);
  }
#if defined(RENODX_TW_TRACED_GI_FORM)
  twattila::material_id::InstallMarks(MARKED_SHADERS);  // before the object motion's: it draws the moving draws itself
  // The half see-through things' borrowed light (R-3372): before the render scale (below) and the grass's fade patch the shaders it is made from.
  if (twattila::surface_export::BorrowAsked()) {
    twattila::borrowed_draws::Install();
  }
#endif
  // Before the Light Bounce's (its callback draws the sun draw again).
  twattila::anti_aliasing::Install(LIGHT_BOUNCE_DRAWS, {.shaders = MOTION_SHADERS,
                                                        .wind_pixel_shader = __motion_wind_past,
                                                        .unit_pixel_shader = __motion_unit_recorded_past,
                                                        .unit_records_compute_shader = __motion_unit_records,
                                                        .capture_pixel_shader = __motion_capture_past,
                                                        .past_compute_shader = __motion_past,
                                                        .body_answers_shader = (ATTILA64 ? std::span<const uint8_t>(__body_answers) : std::span<const uint8_t>()),
                                                        .sea_pixels_shader = (ATTILA64 ? std::span<const uint8_t>(__motion_sea_pixels) : std::span<const uint8_t>()),
                                                        .soldiers = soldiers},
                                   RENDER_SCALE_READS, RENDER_SCALE_VERTEX_SHADERS, FULL_DEPTH_SHADERS,
                                   twattila::view_share::WHOLE_TEXTURES, {.on_demand = true,
                                                                          .at_100 = true,
                                                                          // The HUD layer's blend table (R-2402): the campaign map's interface has shaders no battle trace shows.
                                                                          .all_blends = true});
  twattila::frame_generation::Install(__swap_chain_proxy_vertex_shader_dx11, __swap_chain_proxy_pixel_shader_dx11, &shader_injection,
                                      sizeof(shader_injection), __fg_hdr10, twattila::frame_generation::internal::INJECTION_SLOT, __fg_sdr,
                                      &shader_injection.sdr_linear_output);
  twattila::frame_generation::InstallHaze({.code = __fg_haze, .strength = &shader_injection.uvdistort});
  if constexpr (ATTILA64) {
    twattila::frame_generation::InstallHudLayer(__fg_hud_alpha, __fg_hud_alpha_shown);
  }
  if constexpr (ATTILA64) {
    reshade::register_event<reshade::addon_event::reshade_present>(twattila::anti_aliasing::OnReshadePresent);
  }
  // Ray tracing's sun draw hooks first: the screen-space shadows read its trace.
  // Their lighting buffer's ambient cube at c2 (lighting_VS_PS): the paths' sky; its sun_colour at c1 (B6DA03C5, C64DB947,
  // 9ECED7F8: N.L x the G-buffer's albedo^2 x (1 - its reflectivity) x c1 x 0.004 with c11.x, the shadow): their sun.
  twattila::rt_scene::InstallSunDraws(LIGHT_BOUNCE_DRAWS, 8, 4);
#if defined(RENODX_TW_TRACED_GI_FORM)
  twattila::torch_di_host::InstallFirstSunDraw(LIGHT_BOUNCE_DRAWS);
  twattila::screen_space_shadows::share_above_one = true;
  twattila::screen_space_shadows::split_sheets = true;
#endif
  twattila::screen_space_shadows::Install(LIGHT_BOUNCE_DRAWS);
  if constexpr (ATTILA64) {
    // Behind the hook that binds the mask at t49: what the sun draw reads of the shade, for the light on the waters' beds.
    for (const auto& draw : LIGHT_BOUNCE_DRAWS) {
      if (!draw.standard || draw.mirror_view) continue;
      renodx::utils::command_action::Register(
          twattila::water_light::OnSunDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
    }
  }
  twattila::screen_space_shadows::InstallFoliage(FOLIAGE_VERTEX_SHADERS, AFTER_FOLIAGE_VERTEX_SHADERS);
  // The G-buffer's colour squared (gamma 2).
  twattila::screen_space_shadows::InstallThin(THIN_SHADERS, 2.f);
  twattila::water_effects::water_shaders = WATER_SHADERS;
  twattila::water_effects::light_from_waves = ATTILA64;
  renodx::utils::pipeline::RegisterOnCreateCallback(twattila::water_effects::OnCreateWater);
  if constexpr (ATTILA64) {
    renodx::utils::pipeline::RegisterOnInitCallback(twattila::water_builds::OnInitWater);
    twattila::rt_scene::internal::water_lobe_written = &twattila::water_builds::Written;
    twattila::anti_aliasing::internal::water_lobe = &twattila::water_builds::Lobe;
    twattila::anti_aliasing::internal::clean_water_lobe = &twattila::water_builds::Clean;
    twattila::water_builds::host = {
        .frame = [] {
          const auto& bridge = twattila::dlaa_bridge::bridge;
          float mip_bias = 0.f;
          {
            auto& shown = twattila::anti_aliasing::internal::runtime;
            const std::shared_lock lock(shown.mutex);
            if (shown.render_width != 0 && shown.display_width != 0) {
              mip_bias = std::log2(static_cast<float>(shown.render_width) / static_cast<float>(shown.display_width));
            }
          }
          auto& runtime = twattila::rt_scene::internal::runtime;
          const std::shared_lock lock(runtime.mutex);
          return twattila::water_builds::Frame{.number = runtime.frame,
                                               .lobe_target = runtime.settings.far_water ? bridge.rt_water_lobe.rtv.Get() : nullptr,
                                               .lobe = bridge.rt_water_lobe.srv.Get(),
                                               .lobe_writes = bridge.rt_water_lobe.uav.Get(),
                                               .width = bridge.width,
                                               .height = bridge.height,
                                               .mip_bias = mip_bias,
                                               .flat = runtime.settings.flat_water};
        },
        .before_shared_writes = twattila::dlaa_bridge::BeforeSharedWrites};
  }
  twattila::grass_fade::Install(GRASS_FADE_SHADERS);
  if constexpr (ATTILA64) {
    twattila::ui_limit::Install(UI_LIMIT_SHADERS);
  }
  // Last of the game's shaders' patches: it knows what each came as (object_motion.hpp takes that code).
  twattila::drawn_surface::Install();
  // The AO pass before the ray tracing (the rays' AO goes over the pass's own output), both before the Light Bounce (it
  // draws the sun draws itself: no callback after it runs). Its blur hooks before rt_scene's too: a draw one leaves out
  // stops the callbacks after it (command_action.hpp:376-379), and under Path-Traced Ambient it leaves none out.
  // Sky Light Through Openings (64-bit) copies the ambient cube at the sun draws.
  twattila::ao_pass::Install(AO_DRAWS, &shader_injection, sizeof(shader_injection),
                             std::span(LIGHT_BOUNCE_DRAWS).first(ATTILA64 ? LIGHT_BOUNCE_DRAWS.size() : 0));
  // Batched Unit Capture's corners are made before each bone pack: graphics_hooks.hpp OnPackAnimations where it is
  // hooked; on the port the engine plugin's BeforePack (its BONE_FLUSH row, wanted in OnPresent while the batch is),
  // the row shown while the plugin offers the flush.
  twattila::rt_scene::Host host = twattila::rt_scene::TW_HOST;
  if constexpr (ATTILA64) {
    host.flushes_unit_captures = twattila::attila64_plugin_link::UnitFlushRunsHere;
    host.unit_flush_offered = twattila::attila64_plugin_link::UnitFlushOffered;
#if defined(RENODX_TW_TRACED_GI_FORM)
    // With the page's `.torch_di = ATTILA64` (the row) and torch_di_host's light draws below: this host packs the light surface.
    host.torch_di_ask = twattila::torch_di_host::Ask;
    host.torch_sun_ask = twattila::torch_di_host::AskSun;
    host.sun_share_code = __rt_sun_share;
    host.torch_di_before_bounce = twattila::torch_di_host::PrepareBeforeBounce;
    if (twattila::dlaa_bridge::RecorderAsked()) {
      host.record_surface = twattila::torch_di_host::RecordSurface;
    }
#endif
    // The game's blades shrink with their distance, to nothing at 100 m x Grass Height Distance (grass00_0xF3741248.vs_5_0.hlsl), and
    // leave the rays there [NV: dx12_forest_ray_tracing scattered_objects_write_instances.comp.hlsl:870-875, shrunk toward its own end,
    // then gone]. Under 5 % of their height a traced copy, pressed down as a whole, lies under the ground [OURS OP-455: that share].
    host.grass_end = [] { return 95.f * twattila::grass_fade::internal::height_distance.load(std::memory_order_relaxed); };
    // With the page's `.unified` (the slider's place).
    twattila::rt_scene::internal::unified_installed = twattila::dlaa_bridge::RT_UNIFIED_PATHS;
  } else {
    host.flushes_unit_captures = twattila::graphics_hooks::PacksHooked;
  }
  host.scene_release = true;
  host.keep_placed = ATTILA64;
  // A recording holds the shared texture, its numbers and its rows behind their corners: while one is asked for the draws go that way.
  host.corner_pieces = ATTILA64 && !twattila::dlaa_bridge::RecorderAsked();
  if (host.corner_pieces) {
    host.smoke_piece_shader = __rt_smoke_piece;
    host.smoke_cards_piece_shader = __rt_smoke_cards_piece;
  }
  host.drawn_surface = [](ID3D11DeviceContext* native) {
    const auto drawn = twattila::object_motion::Target(native, twattila::camera_cut::frame_number.load(std::memory_order_relaxed));
    return std::array{drawn.drawn_depth, drawn.drawn_face};
  };
#if defined(RENODX_TW_TRACED_GI_FORM)
  host.light_copy = __rt_light_copy;  // the light buffer's twin for the reflections' hits
  // Rays reflect on every surface that shines: the reflection pass's cube goes with them, and our builds of its blurs know their marks.
  host.environment_copy = __rt_environment_copy;
  host.whole_blurs = twattila::ssr_nvidia::PrepareBlurs;
#endif
  if constexpr (ATTILA64) {
    host.fog_numbers = __rt_fog_numbers;  // the battle fog's numbers for the helper
    host.fog_strength = &shader_injection.fog_strength;
    host.fog_march = true;
    host.ground_colour = __rt_ground;
  }
  // aa_rr_guides' roughness: the traced lobe's linear roughness (R-2033).
  host.lobe_roughness_guide = true;
  host.occlusion_round_normal = true;
  if constexpr (ATTILA64) {
    host.game_input_layout = twattila::object_motion::RestoreInputLayout;
  }
  // The campaign map's scale [OURS: no official number, the map has no one scale]: Thrones' map, of this engine, is the makers'
  // own 25 m a unit (its sea's absorption against a battle's), and this map's trees stand at 0.04 to 0.055 units a metre (drawn
  // at 0.4 of their model). Its buildings and wonders stand at 0.012 to 0.017 (0.42 and 0.4 of their models).
  host.campaign_metre = 0.04f;
  host.sun_ao_whole_view = true;
#ifdef TWATTILA_HIT_MATERIALS
  host.sea_floor_pixel_shaders = twattila::rt_terrain::SEA_FLOOR;
  host.use_ground = [](uint32_t size) { twattila::rt_terrain::Use(size, size != 0); };
  host.take_ground = TakeGround;
#endif
  twattila::rt_scene::Install(SCENE_SHADERS, AO_DRAWS, host);
#if defined(RENODX_TW_TRACED_GI_FORM)
  twattila::ao_pass::InstallShared(AO_DRAWS);
#endif
  twattila::ao_readers::Install(AO_READERS);
  twattila::rt_scene::InstallCutOuts(0xF79BFB14, UNIT_CUT_OUT_PIXEL_SHADERS, RIGID_CUT_OUT_PIXEL_SHADERS);  // rigidcommon ps30_shadow_alpha_test
  for (const uint32_t shader_hash : CAMPAIGN_SHADERS) {
    renodx::utils::command_action::Register(
        OnCampaignDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  if constexpr (ATTILA64) {
    // Every build of the sea: rt_positions lifts the pixels under it onto it only in frames marked as the campaign's.
    for (const uint32_t shader_hash : twattila::forward_shadows::CAMPAIGN_SEA) {
      renodx::utils::command_action::Register(
          OnCampaignDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
    }
  }
#ifdef TWATTILA_HIT_MATERIALS
  const bool layers_traced = twattila::see_through::Test() == twattila::see_through::Asked::RAYS;
  twattila::see_through_capture::Install(layers_traced);
  twattila::rt_material::surfaces.Install(HIT_VALUES, __rt_surface_constants, layers_traced);
  twattila::rt_terrain::Install(__rt_terrain_heights);
  for (const auto& shader : twattila::rt_terrain::SHADERS) {
    renodx::utils::command_action::Register(
        twattila::rt_terrain::OnDraw, {.shader_hash = shader.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t shader_hash : twattila::rt_material::ROCK_MATERIALS) {
    renodx::utils::command_action::Register(
        twattila::rt_scene::OnRockDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
#endif
  // The point lights' ray-traced shadows (their light shaders replaced: shaders/pointlight00-07), and with the game's point
  // light shadows (pointlight08-39, after them: their hook reads what InstallPointLights' bound).
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Before the point lights' own hooks: one of them can draw the light itself.
  for (const uint32_t shader_hash : twattila::rt_scene::TORCH_AO_SHADERS) {
    renodx::utils::command_action::Register(
        twattila::rt_scene::OnTorchAmbientDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
#endif
  twattila::rt_scene::InstallPointLights(twattila::rt_scene::POINT_LIGHT_SHADERS);
  twattila::rt_scene::InstallPointShadowLights(&rt_sliders.game_point_shadows);
  twattila::rt_scene::InstallLinearFalloff(twattila::rt_scene::LINEAR_FALLOFF_LIGHT_SHADERS);
#if defined(RENODX_TW_TRACED_GI_FORM)
  twattila::torch_di_host::Install(LIGHT_BOUNCE_DRAWS);
  // Behind the hooks that read the game's own instances and arguments, before one that draws the light itself (torch_body.hpp).
  twattila::torch_body::Install(&faster_torch_light_row);
#endif
  // The battle fog's ray-traced shadows (its shader replaced: shaders/battlefog00).
  twattila::rt_scene::InstallFogShadows(twattila::rt_scene::FOG_SHADERS);
  if constexpr (ATTILA64) {
    twattila::rt_scene::InstallSkyCover();  // whatever the rows say: the sky's cube is drawn at a change of weather alone
  }
  if constexpr (ATTILA64) {
    // Its own registration, after the fog shadows' on the same draw, before the particles' layer. The fog of the game's MSAA
    // (A538288B) makes no copy: no upscaler there.
    twattila::anti_aliasing::InstallColorBefore(twattila::rt_scene::FOG_SHADERS, ColorBeforeDraws());
  }
  // Smoke's ray-traced shadows (the lit particles streamed out).
  twattila::rt_scene::InstallSmokeShadows(CARD_VERTEX_SHADERS, twattila::rt_scene::LIT_PARTICLE_PIXEL_SHADERS);
  if constexpr (ATTILA64) {
    twattila::smoke_map::SetCardShaders(
        {.list = __smoke_cards_list, .vertex = __smoke_cards_splat_vs, .geometry = __smoke_cards_splat_gs, .pixel = __smoke_cards_splat});
    twattila::smoke_map::SetShareShader(__smoke_map_apply_share);
  }
  // Ray-Traced Shadows Only: the sun's shadow map's casters skipped (the map the sun draws read); the forward passes that
  // read it (near grass, particles) take the rays' shadows instead.
  twattila::rt_scene::InstallShadowsOnly();
  if constexpr (ATTILA64) {
    // The port: shadow_pass at the lookup that finds the 64-bit engine plugin ready (attila64_plugin_link::Lookup).
    twattila::attila64_plugin_link::Install();
  } else {
    twattila::shadow_pass::Install();
  }
  if constexpr (ATTILA64) {
    // The game's forward passes and their t49, in the main view alone (R-2041).
    twattila::forward_shadows::Install();
  } else {
    // The 32-bit add-on is frozen: each comparison of the four.
    twattila::screen_space_shadows::PatchForwardShadows(twattila::rt_scene::FORWARD_SHADOW_READERS);
    twattila::rt_scene::InstallShadowReaders(twattila::rt_scene::FORWARD_SHADOW_READERS);
  }
  // The particles' as before (their layer's own gate).
  twattila::screen_space_shadows::PatchForwardShadows(twattila::rt_scene::PARTICLE_SHADOW_READERS);
  twattila::rt_scene::InstallShadowReaders(twattila::rt_scene::PARTICLE_SHADOW_READERS);
  twattila::rt_scene::InstallShadowReaders(twattila::rt_scene::PARTICLE_BUILD_READERS);
  // Each effect's own VFX Brightness slider, told by its picture.
  twattila::effect_sheets::Install(std::span(twattila::rt_scene::LIT_PARTICLE_PIXEL_SHADERS), [] {
    return shader_injection.vfxweather != shader_injection.vfxbasebrightness || shader_injection.vfxsnow != shader_injection.vfxbasebrightness;
  });
  if constexpr (ATTILA64) {
    // After the readers' own hook, which also serves surface shaders.
    twattila::rt_scene::InstallSmokeLight(twattila::rt_scene::PARTICLE_SHADOW_READERS);
    twattila::rt_scene::InstallSmokeLight(twattila::rt_scene::PARTICLE_BUILD_READERS);
  }
  if constexpr (ATTILA64) {
    for (const uint32_t hash : twattila::water_builds::SHADERS) {
      renodx::utils::command_action::Register(
          twattila::water_builds::OnWaterBuild, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
    }
  }
  for (const auto& water : WATER_SHADERS) {
    renodx::utils::command_action::Register(
        twattila::water_effects::OnWaterDraw, {.shader_hash = water.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
    if constexpr (ATTILA64) {
      renodx::utils::command_action::Register(
          twattila::water_effects::OnWaterBed, {.shader_hash = water.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
      if (water.caustics) {
        renodx::utils::command_action::Register(
            twattila::water_light::OnWaterLightDraw, {.shader_hash = water.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
      }
#ifdef TWATTILA_HIT_MATERIALS
      renodx::utils::command_action::Register(
          twattila::rt_scene::OnWaterForRays, {.shader_hash = water.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &water);
#endif
    }
  }
  if constexpr (ATTILA64) {
    // The battle's waters take the sun's shadow on their own surface (R-2409): after all else that binds for their draws.
    // Then the solid things of its forward passes (R-3372), behind their switch.
    if (twattila::surface_export::Asked()) twattila::screen_space_shadows::KeepWholeLight(twattila::surface_export::Shaders());
    twattila::late_light::Install({
        .frame = [] {
          const auto& bridge = twattila::dlaa_bridge::bridge;
          auto& runtime = twattila::rt_scene::internal::runtime;
          const std::shared_lock lock(runtime.mutex);
          // As the forward passes at t49 (rt_scene.hpp OnShadowReaderDraw).
          auto* const smoked = twattila::smoke_map::Dimmed();
          const bool bounced = twattila::rt_scene::internal::LateBounceNow();
          const bool reflected = twattila::rt_scene::internal::LateReflectionNow();
          return twattila::late_light::Frame{
              .number = runtime.frame,
              .shadows_only = twattila::rt_scene::internal::active.load(std::memory_order_relaxed) && runtime.settings.shadows_only,
              .traced = runtime.traced_frame == runtime.frame,
              .occluded = runtime.occlusion_frame == runtime.frame,
              .occlusion = (smoked != nullptr) ? smoked : runtime.objects.occlusion_srv.Get(),
              .tint = runtime.settings.coloured_shadows ? bridge.rt_tint.srv.Get() : nullptr,
              .render_size = {runtime.positions.size[0], runtime.positions.size[1]},
              .camera = {runtime.positions.camera[0], runtime.positions.camera[1], runtime.positions.camera[2]},
              .clip_to_eye = (runtime.eye[3] != 0.f ? runtime.positions.inverse_view_projection : std::array<float, 16>{}),
              .ambient_replaced = twattila::rt_scene::internal::PathsReplaceAmbientNow(),
              .bounce_strength = runtime.bounce_strength,
              .sun = bridge.rt_sun.srv.Get(),
              .environment = runtime.objects.environment.Get(),
              .textures = {.depth_target = bridge.rt_late_depth.rtv.Get(), .depth = bridge.rt_late_depth.srv.Get(),
                           .surface_target = bridge.rt_late_surface.rtv.Get(), .surface = bridge.rt_late_surface.srv.Get(),
                           .visibility = bridge.rt_late_visibility.srv.Get(), .tint = bridge.rt_late_tint.srv.Get(),
                           .tint_target = bridge.rt_late_tint.uav.Get(), .bounce = (bounced ? bridge.rt_late_bounce.srv.Get() : nullptr),
                           .bounce_target = bridge.rt_late_bounce.uav.Get(),
                           .reflection = (reflected ? bridge.rt_late_reflection.srv.Get() : nullptr),
                           .reflection_target = bridge.rt_late_reflection.uav.Get(),
                           .torches = (twattila::rt_scene::internal::LateTorchesNow() ? bridge.rt_late_torches.srv.Get() : nullptr),
                           .torches_target = bridge.rt_late_torches.uav.Get(),
                           .solid_surface = {{{.target = bridge.rt_late_material.rtv.Get(), .view = bridge.rt_late_material.srv.Get()},
                                              {.target = bridge.rt_late_drawn.rtv.Get(), .view = bridge.rt_late_drawn.srv.Get()}}},
                           .width = bridge.width, .height = bridge.height}};
        },
        .whole_light = twattila::screen_space_shadows::WholeLight,
        .waves = twattila::water_builds::DrawnWaves,
        .with_waves = twattila::water_builds::WithWaves,
        .before_shared_writes = twattila::dlaa_bridge::BeforeSharedWrites,
        .trace = [](ID3D11DeviceContext* native, uint32_t layer) {
          twattila::dlaa_bridge::LateRequest request;
          bool denoised = false;
          {
            auto& runtime = twattila::rt_scene::internal::runtime;
            const std::shared_lock lock(runtime.mutex);
            const bool solid = layer == twattila::dlaa_bridge::RT_LATE_SOLID;
            request = {.frame = runtime.frame,
                       .size = {runtime.positions.size[0], runtime.positions.size[1]},
                       .inverse_view_projection = runtime.positions.inverse_view_projection,
                       .layer = layer,
                       .bounced = solid && twattila::rt_scene::internal::LateBounceNow(),
                       .reflected = solid && twattila::rt_scene::internal::LateReflectionNow(),
                       .torched = solid && twattila::rt_scene::internal::LateTorchesNow()};
            // Their movement for the denoisers behind this request: the sun's at NRD, the bounced light's wherever Ray Reconstruction does not run.
            denoised = twattila::rt_scene::internal::NrdAsked(runtime.settings) || (request.bounced && !twattila::dlaa_bridge::bridge.reconstructing);
          }
          if (denoised) twattila::anti_aliasing::WriteLateGuides(native, layer == twattila::dlaa_bridge::RT_LATE_WATER);
          return twattila::dlaa_bridge::TraceLate(native, request);
        },
        .restore_bindings = twattila::object_motion::internal::RestoreBindings,
        .smoke = twattila::smoke_map::OnSurface,
        .without_ambient = [](ID3D11DeviceContext* native, ID3D11Buffer* lighting) {
          const std::unique_lock lock(twattila::rt_scene::internal::runtime.mutex);
          return twattila::rt_scene::internal::WithoutAmbientCube(native, lighting);
        },
        .without_environment = [](ID3D11DeviceContext* native, ID3D11Buffer* lighting) {
          const std::unique_lock lock(twattila::rt_scene::internal::runtime.mutex);
          return twattila::rt_scene::internal::WithoutEnvironment(native, lighting);
        },
    });
    reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnLateLightBind);
    reshade::register_event<reshade::addon_event::destroy_device>(twattila::late_light::OnDestroyDevice);
    if (twattila::see_through::Test() != twattila::see_through::Asked::OFF) {
      twattila::see_through::Install({
          .traced = [] { return twattila::rt_scene::internal::active.load(std::memory_order_relaxed) && twattila::dlaa_bridge::bridge.ray_tracing; },
          .in_rays = [] {
#ifdef TWATTILA_HIT_MATERIALS
            if (twattila::see_through_capture::Asked()) return twattila::see_through_capture::LastDrawTaken();
#endif
            return twattila::rt_scene::internal::late_draw_in_rays.load(std::memory_order_relaxed);
          },
          .textures = [] {
            const auto& bridge = twattila::dlaa_bridge::bridge;
            return twattila::see_through::Textures{.answer = bridge.rt_see_through.srv.Get(), .answer_target = bridge.rt_see_through.uav.Get(),
                                                   .alpha_target = bridge.rt_see_through_alpha.uav.Get(), .depth_target = bridge.rt_see_through_depth.uav.Get()};
          },
          .before_shared_writes = twattila::dlaa_bridge::BeforeSharedWrites,
#ifdef TWATTILA_HIT_MATERIALS
          .trace = [](ID3D11DeviceContext* native) {
            twattila::dlaa_bridge::LateRequest request;
            {
              auto& runtime = twattila::rt_scene::internal::runtime;
              const std::shared_lock lock(runtime.mutex);
              if (runtime.traced_frame != runtime.frame) return false;
              const auto layers = twattila::see_through_capture::Scene();
              if (layers.draws.empty()) return false;
              request = {.frame = runtime.frame,
                         .size = {runtime.positions.size[0], runtime.positions.size[1]},
                         .inverse_view_projection = runtime.positions.inverse_view_projection,
                         .layer = twattila::dlaa_bridge::RT_LATE_SEE_THROUGH,
                         .see_through_layers = twattila::see_through::LAYERS,
                         .layers = layers};
            }
            // The draws' lists are the game's thread's, which this is.
            const bool traced = twattila::dlaa_bridge::TraceLate(native, request);
            twattila::see_through_capture::EndScene();
            return traced;
          },
#endif
      });
      reshade::register_event<reshade::addon_event::destroy_device>(twattila::see_through::OnDestroyDevice);
    }
  }
  if constexpr (ATTILA64) {
    // What fades (208 builds, ps30_alpha_overlay*: missiles, soldiers, siege engines) writes depth after the reflection pass, into a picture of their
    // own that this one draw then lays over the scene (the sky writes the clear's 1, the campaign's shroud its own copy of the depth).
    renodx::utils::command_action::Register(
        twattila::anti_aliasing::OnLateDepthDraw, {.shader_hash = 0x897B04AF, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
#if defined(RENODX_TW_TRACED_GI_FORM)
  twattila::light_bounce::internal::material_id_of = twattila::material_id::View;
  // The ground's light for the half see-through things (R-3372): behind all that binds for the sun draws, and before the Light Bounce, whose
  // callback draws them itself.
  if (twattila::surface_export::BorrowAsked()) {
    twattila::borrowed_ground::Install(LIGHT_BOUNCE_DRAWS, [] {
      const twattila::light_bounce::FrameBounce bounce = twattila::light_bounce::BounceOfFrame();
      uint64_t torch_frame = 0;
      uint64_t torch_parts_frame = 0;
      {
        const auto& torch_state = twattila::torch_di_host::internal::state;
        const std::shared_lock lock(torch_state.mutex);
        torch_frame = torch_state.composited_frame;
        torch_parts_frame = torch_state.parts_frame;
      }
      const auto& bridge = twattila::dlaa_bridge::bridge;
      auto& runtime = twattila::rt_scene::internal::runtime;
      const std::shared_lock lock(runtime.mutex);
      const bool traced = runtime.traced_frame == runtime.frame;
      const bool reflected = runtime.settings.reflections && runtime.reflected && runtime.reflected_frame == runtime.frame;
      twattila::borrowed_ground::Frame frame = {
          .sun_from_rays = twattila::rt_scene::internal::active.load(std::memory_order_relaxed) && runtime.settings.shadows_only && traced
                           && runtime.occlusion_frame == runtime.frame,
          .view_size = {runtime.positions.size[0], runtime.positions.size[1]},
          .clip_to_eye = (runtime.eye[3] != 0.f ? runtime.positions.inverse_view_projection : std::array<float, 16>{}),
          .places = (traced ? bridge.rt_positions.srv.Get() : nullptr),
          .faces = (traced ? bridge.rt_geo_normal.srv.Get() : nullptr),
          .sun = bridge.rt_sun.srv.Get(),
          .bounce = bounce,
          .reflection = (reflected ? bridge.rt_reflection.srv.Get() : nullptr),
          .reflection_whole = reflected && runtime.reflect_whole,
          .reflection_lobe = runtime.settings.reflection_squared_lobe,
          .reflection_occlusion = shader_injection.reflection_occlusion,
          .eye = {runtime.eye[0], runtime.eye[1], runtime.eye[2]},
          .ray_reconstruction = bridge.reconstructing,
      };
      if (torch_frame == runtime.frame) {
        // As the torches' draws added them (torch_di.hpp OnLightDraw): NRD's pair alone puts their matte light into the bounce, and only where it could.
        // Else in their two parts; a sum (its draw in parts could not be made) says nothing of either and lends nothing.
        frame.torches_shine = runtime.torch_light_frame == runtime.frame && runtime.torch_light == twattila::torch_pair::TorchLight::SHINE;
        if (frame.torches_shine || torch_parts_frame == runtime.frame) {
          frame.torches = {bridge.rt_di_light[0].srv.Get(), bridge.rt_di_light[1].srv.Get()};
        }
      }
      return frame;
    });
    reshade::register_event<reshade::addon_event::destroy_device>(twattila::borrowed_ground::OnDestroyDevice);
    reshade::register_event<reshade::addon_event::destroy_device>(twattila::borrowed_draws::OnDestroyDevice);
  }
#endif
  twattila::light_bounce::Install(LIGHT_BOUNCE_DRAWS);
  twattila::screen_space_shadows::SetExtraOcclusion(&twattila::rt_scene::Occlusion);
  twattila::screen_space_shadows::SetSmokeOcclusion(&twattila::smoke_map::Occlusion);
  twattila::rt_scene::SetFogSmoke(&twattila::smoke_map::MakeForFog);
  twattila::rt_scene::SetSmokeDimmed(&twattila::smoke_map::Dimmed);
  // After the smoke's capture on the same draws (it sees the game's targets and camera).
  static constexpr auto PARTICLE_PICTURES = [] {
    std::array<twattila::particle_layer::PixelShaderSlots, twattila::rt_scene::LIT_PARTICLE_PIXEL_SHADERS.size()> slots = {};
    std::ranges::transform(twattila::rt_scene::LIT_PARTICLE_PIXEL_SHADERS, slots.begin(), [](const auto& shader) {
      return twattila::particle_layer::PixelShaderSlots{.hash = shader.hash, .diffuse = shader.diffuse, .constants = shader.constants};
    });
    return slots;
  }();
  twattila::particle_layer::Install(twattila::rt_scene::PARTICLE_VERTEX_SHADER_HASHES, PARTICLE_LAYER_READERS,
                                    {.pictures = PARTICLE_PICTURES, .small_shader = __particle_small});
  if constexpr (ATTILA64) {
    // FSR's masks for the lit particles. Not the particles' overlay (B7F72E2D, AC4F3EC6, BEFF28E2), distortion, shadow and wireframe
    // passes, the borders and the fire arcs: they write no cover, and what reaches the lit scene shows in the picture before particles.
    twattila::anti_aliasing::InstallFsrMasks(twattila::rt_scene::LIT_PARTICLE_PIXEL_SHADER_HASHES, __aa_fsr_masks);
    twattila::particle_layer::cover_source = {.target = twattila::anti_aliasing::LayerCover, .blend = twattila::anti_aliasing::LayerCoverBlend};
  }
  // After the particles' layer on the same draws: the upscaler takes the scene with them in it.
  if constexpr (ATTILA64) {
    twattila::anti_aliasing::InstallSceneReaders(
        {.readers = SCENE_READERS, .points_shaders = SCENE_POINTS_SHADERS, .exposure_shader = __exposure, .late_draws = SCENE_LATE_DRAWS});
  }
  // After the upscaler's on the same draw: its result and cb12's share of it are bound then.
  for (const uint32_t shader_hash : EXPOSURE_METER_SHADERS) {
    renodx::utils::command_action::Register(
        OnExposureMeterDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t shader_hash : SCENE_POINTS_SHADERS) {
    renodx::utils::command_action::Register(
        OnExposurePointsDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  twattila::bloom_every_pixel::Install();
  twattila::anti_aliasing::InstallSharpener(&SharpenFrame);

  reshade::register_event<reshade::addon_event::destroy_device>(twattila::water_effects::OnDestroyDevice);
  if constexpr (ATTILA64) {
    reshade::register_event<reshade::addon_event::destroy_device>(twattila::water_light::OnDestroyDevice);
#ifdef TWATTILA_HIT_MATERIALS
    reshade::register_event<reshade::addon_event::destroy_device>(twattila::rt_water::OnDestroyDevice);
#endif
    reshade::register_event<reshade::addon_event::destroy_device>(twattila::water_builds::OnDestroyDevice);
  }
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::particle_layer::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::effect_sheets::OnDestroyDevice);
  twattila::device_loss::InstallLast();

  attached = true;
  return true;
}

void DetachAddon() {
  if (!attached) return;

  twattila::device_loss::Uninstall();
  twattila::buffer_pool::Uninstall();
  if constexpr (ATTILA64) {
    reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::late_light::OnDestroyDevice);
    reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnLateLightBind);
    reshade::unregister_event<reshade::addon_event::copy_resource>(OnLateLightCopy);
    twattila::late_light::Uninstall();
    if (twattila::see_through::Test() != twattila::see_through::Asked::OFF) {
      reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::see_through::OnDestroyDevice);
      twattila::see_through::Uninstall();
    }
  }
#if defined(RENODX_TW_TRACED_GI_FORM)
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::borrowed_draws::OnDestroyDevice);
  twattila::borrowed_draws::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::borrowed_ground::OnDestroyDevice);
  twattila::borrowed_ground::Uninstall();
#endif
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::particle_layer::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::effect_sheets::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::water_effects::OnDestroyDevice);
  if constexpr (ATTILA64) {
    reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::water_light::OnDestroyDevice);
#ifdef TWATTILA_HIT_MATERIALS
    reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::rt_water::OnDestroyDevice);
#endif
    reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::water_builds::OnDestroyDevice);
  }
  twattila::particle_layer::Uninstall();
  twattila::effect_sheets::Uninstall();
  reshade::unregister_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::unregister_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::unregister_event<reshade::addon_event::present>(OnPresent);
  if constexpr (ATTILA64) {
    reshade::unregister_event<reshade::addon_event::copy_resource>(OnCopyPresentPicture);
    reshade::unregister_event<reshade::addon_event::destroy_resource>(OnDestroyPresentPicture);
    reshade::unregister_event<reshade::addon_event::update_texture_region>(OnUpdateOverlay);
    twattila::soldier_host::Uninstall();
    // No soldiers for rays that are gone: the quick test's value back (Soldiers Out of View), the reach at the link's end.
    if (graphics_found) {
      std::array quick_test = {fast_soldier_culling};
      tw::engine_tweaks::Update(L"empire.retail.dll", quick_test, nullptr, &graphics_found, graphics_status);
    }
    soldier_reach_state = {};
    // Before the modules its callbacks call are uninstalled (a present still in flight looks up and registers nothing
    // after it).
    twattila::attila64_plugin_link::Uninstall();
  }
  twattila::cpu_sets::Stop();
  twattila::test_hooks::Uninstall();
  twattila::pass_timing::Uninstall();
  if constexpr (ATTILA64) {
    twattila::forward_census::Uninstall();
  }
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::light_bounce::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::screen_space_shadows::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::smoke_map::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::ao_pass::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::ao_at_sun::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::anti_aliasing::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::nis_sharpen::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::scene_exposure::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::bloom_every_pixel::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::rt_scene::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::ssr_hiz::OnDestroyDevice);
#if defined(RENODX_TW_TRACED_GI_FORM)
  twattila::ssr_nvidia::Uninstall();
  twattila::battle_fog::Uninstall();
#endif
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::grass_fade::OnDestroyDevice);
  if constexpr (ATTILA64) {
    reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::fog_layers::OnDestroyDevice);
  }
  twattila::engine_tests::StopAtStart(&at_start_stop);
  if constexpr (ATTILA64) {
    // The next image makes its own cells: only the game's memory is kept for it.
    for (tw::engine_tweaks::Option* option : graphics_options) {
      for (tw::engine_tweaks::Tweak& tweak : option->tweaks) {
        if (twattila::attila64_plugin_link::IsRestartCell(tweak.value)) {
          tweak.value = nullptr;
        }
      }
    }
  }
  tw::engine_tweaks::Uninstall(graphics_options, !ATTILA64);
  twattila::effect_update::Detach();
  twattila::engine_code::Uninstall();
#if defined(TWATTILA_DRAW_RECORDING)
  // A fold still open on this thread is closed before the pool stops (its workers wait for the publish).
  twattila::draw_recording::CloseFoldAtPresent();
#endif
  // Before the users' Uninstall frees their memory and the module reference: a job open on another thread keeps the pool (and
  // the users keep their memory then).
  twattila::worker_pool::Stop();
#if defined(TWATTILA_DRAW_RECORDING)
  // After the engine code's Uninstall: the memory the sites use goes only when none is left in.
  twattila::draw_recording::Uninstall(twattila::engine_code::DrawRecordingSitesIn());
#endif
  twattila::graphics_hooks::Uninstall();
  twattila::shadow_pass::Uninstall();
  twattila::graphics_hooks::shadow_map::Uninstall();
#ifdef TWATTILA_HIT_MATERIALS
  renodx::utils::command_action::Unregister(twattila::rt_scene::OnRockDraw);
  renodx::utils::command_action::Unregister(twattila::rt_terrain::OnDraw);
  twattila::rt_terrain::Uninstall();
  twattila::rt_material::Uninstall();
#endif
  renodx::utils::command_action::Unregister(OnCampaignDraw);
  renodx::utils::command_action::Unregister(OnGrassDumpDraw);
#if defined(RENODX_TW_TRACED_GI_FORM)
  twattila::torch_body::Uninstall();
  twattila::torch_di_host::Uninstall();
#endif
  if constexpr (ATTILA64) {
    renodx::utils::command_action::Unregister(twattila::water_builds::OnWaterBuild);
    renodx::utils::pipeline::UnregisterOnInitCallback(twattila::water_builds::OnInitWater);
    twattila::grass_once::Uninstall();
  }
  renodx::utils::command_action::Unregister(twattila::water_effects::OnWaterDraw);
  if constexpr (ATTILA64) {
    renodx::utils::command_action::Unregister(twattila::water_light::OnWaterLightDraw);
    renodx::utils::command_action::Unregister(twattila::water_light::OnSunDraw);
    renodx::utils::command_action::Unregister(twattila::water_effects::OnWaterBed);
#ifdef TWATTILA_HIT_MATERIALS
    renodx::utils::command_action::Unregister(twattila::rt_scene::OnWaterForRays);
#endif
    renodx::utils::command_action::Unregister(twattila::anti_aliasing::OnLateDepthDraw);
  }
  renodx::utils::command_action::Unregister(OnExposureMeterDraw);
  renodx::utils::command_action::Unregister(OnExposurePointsDraw);
  // The registrations outlive this image (cross_addon::Shared), and ReShade loads the add-on again, often at another address.
  renodx::utils::command_action::Unregister(OnExposureDumpDraw);
#if defined(RENODX_TW_TRACED_GI_FORM)
  renodx::utils::command_action::Unregister(twattila::material_id::OnMarkedDraw);
#endif
  twattila::scene_exposure::Release();
  twattila::bloom_every_pixel::Uninstall();
  twattila::anti_aliasing::Uninstall();
  twattila::nis_sharpen::Release();
  if constexpr (ATTILA64) {
    reshade::unregister_event<reshade::addon_event::reshade_present>(twattila::anti_aliasing::OnReshadePresent);
  }
  twattila::frame_generation::Uninstall();
  twattila::screen_space_shadows::Uninstall();
  renodx::utils::pipeline::UnregisterOnCreateCallback(twattila::water_effects::OnCreateWater);
  twattila::grass_fade::Uninstall();
  if constexpr (ATTILA64) {
    twattila::fog_layers::Uninstall();
  }
  if constexpr (ATTILA64) {
    twattila::ui_limit::Uninstall();
  }
  twattila::drawn_surface::Uninstall();
  twattila::light_bounce::Uninstall();
  twattila::ao_readers::Uninstall();
  twattila::ao_at_sun::Uninstall();
  twattila::ao_pass::Uninstall();
  twattila::rt_scene::Uninstall();
  twattila::screen_space_shadows::SetExtraOcclusion(nullptr);
  twattila::screen_space_shadows::SetSmokeOcclusion(nullptr);
  twattila::rt_scene::SetFogSmoke(nullptr);
  twattila::rt_scene::SetSmokeDimmed(nullptr);
  twattila::smoke_map::Uninstall();
  talesofarise::pixel_trace::Stop();

  twattila::draw_dispatch::Use(DLL_PROCESS_DETACH);
  renodx::mods::shader::Use(DLL_PROCESS_DETACH, custom_shaders, &shader_injection);

#if !defined(_WIN64)
  reshade::unregister_event<reshade::addon_event::present>(twattila::rt_scene::OnPresentAddressSpace);
#endif
  renodx::mods::swapchain::Use(DLL_PROCESS_DETACH, &shader_injection);

  renodx::utils::settings::Use(DLL_PROCESS_DETACH, &settings, nullptr);

  if constexpr (ATTILA64) {
    stood_down_apis = 0;
    identity_read = false;
    framebridge_on = false;
    waving_flags_on = false;
    {
      const std::unique_lock lock(start_files_state.mutex);
      start_files_state.rows = {};
    }
    twattila::frame_trace::SetGameCode("", 0, {});
    present_picture = 0;
    picture_warned = false;
    buffer_overlay_logged = false;
    picture_overlay_logged = false;
    fewer_constant_uploads_logged = false;
    tone_mapper_target_warned = false;
  }

  attached = false;
}

// The port never releases its D3D11 device, so ReShade never unloads the add-on (AddonUninit) when the game quits:
// OnExitProcess runs it on entry to ExitProcess, while the other threads still run and the loader lock is not held.
// ExitProcess ends those threads first and then sends DLL_PROCESS_DETACH under the loader lock, where Microsoft's DllMain
// rules forbid this work (waits for threads, calls into other modules; DllMain / Dynamic-Link Library Best Practices).
// Without decltype: clang keeps ExitProcess's noreturn in the type, which OnExitProcess (it returns from AddonUninit) lacks.
void(WINAPI* exit_process)(UINT) = &ExitProcess;
std::vector<renodx::utils::detour::Function> exit_hooks;
tw::native_hooks::Lifetime exit_hook_lifetime;

}  // namespace

extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon_module, HMODULE) {
  if constexpr (ATTILA64) {
    // From OnExitProcess too: its call goes to ExitProcess itself then (Detours sets exit_process back).
    try {
      exit_hook_lifetime.Uninstall(&exit_hooks);
    } catch (const std::exception& error) {
      renodx::utils::log::e("[Total War] 64-bit Attila: the exit hook could not be removed; add-on retained until process exit: ", error.what());
    }
  }
  DetachAddon();
  renodx::utils::settings::Use(DLL_PROCESS_DETACH, &settings);  // StandAside's page (DetachAddon takes the add-on's own)
  twattila::dlaa_bridge::Shutdown();
  if (addon_registered) {
    reshade::unregister_addon(addon_module);
    addon_registered = false;
  }
}

namespace {

// On the frame thread (or before any frame) the unload runs as ReShade's would on it: no present in flight. Another thread's
// exit, and a crash exit (an unhandled exception said once by OnUnhandled, or an unhandled stack overflow kept by
// KeepOverflow), leave the add-on to Windows (as before).
void WINAPI OnExitProcess(UINT exit_code) {
  if (!twattila::device_loss::unhandled_logged.load() && !twattila::device_loss::overflow_unhandled.load()) {
    const uint32_t frame_thread = twattila::device_loss::present_thread.load(std::memory_order_relaxed);
    if (frame_thread == 0 || frame_thread == GetCurrentThreadId()) {
      renodx::utils::log::i(std::format("[Total War] 64-bit Attila: the game exits (code {}) with its D3D11 device: the add-on unloads here.", exit_code));
      AddonUninit(addon_module_handle, nullptr);
    } else {
      renodx::utils::log::w("[Total War] 64-bit Attila: the game exits on another thread than the frame thread: the add-on stays loaded.");
    }
  }
  exit_process(exit_code);
}

}  // namespace

extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon_module, HMODULE) {
  addon_module_handle = addon_module;
  if (!addon_registered) {
    if (!twattila::old_addon_files::Register(addon_module, L"renodx-twattila")) return false;
    addon_registered = true;
  }

  if (twattila::old_addon_files::StandAside(addon_module, L"renodx-twattila", &settings)) return true;
  if (!AttachAddon()) return false;
  if constexpr (ATTILA64) {
    // Nothing runs ExitProcess while the game starts or plays (CALLER_GUARANTEES_QUIESCENCE).
    if (exit_hooks.empty()) {
      exit_hooks.emplace_back(&exit_process, &OnExitProcess, renodx::utils::detour::ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE);
      try {
        exit_hook_lifetime.Install(exit_hooks);
      } catch (const std::exception& error) {
        exit_hooks.clear();
        renodx::utils::log::w("[Total War] 64-bit Attila: the exit hook could not be installed (the add-on stays loaded at exit): ", error.what());
      }
    }
  }
  return true;
}

BOOL APIENTRY DllMain(HMODULE h_module, DWORD fdw_reason, LPVOID lpv_reserved) {
  switch (fdw_reason) {
    case DLL_PROCESS_ATTACH:
      addon_module_handle = h_module;
      // Not FALSE when ReShade refuses it (an older file of this add-on runs): after a FALSE the CRT's thread_local cleanup faults
      // in the loader (ntdll c0000005). AddonInit fails instead, and its line in the log names the older file.
      addon_registered = reshade::register_addon(h_module);
      break;

    case DLL_PROCESS_DETACH:
      // ReShade calls AddonUninit before an explicit unload. During process
      // termination, avoid calling into ReShade or RenoDX under the loader lock.
      if (lpv_reserved == nullptr && addon_registered) {
        reshade::unregister_addon(h_module);
        addon_registered = false;
      }
      break;
  }

  return TRUE;
}
