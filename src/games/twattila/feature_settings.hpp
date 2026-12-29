/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "../../utils/settings.hpp"
#include "./anti_aliasing.hpp"
#include "./lighting_settings.hpp"
#include "./screen_space_lights.hpp"
#include "./screen_space_shadows.hpp"
#include "./settings_pages.hpp"
#include "./ssr_hiz.hpp"
#include "./upscaler_feed.hpp"

// The Total War addons' Screen-Space Shadows and Anti-Aliasing settings (Graphics 1 of 2, after the AO and GI): their
// sliders, settings and the modules' settings from them (their sections and Settings Mode's pages: settings_pages.hpp).
namespace twattila::feature_settings {

struct SssSliders {
  float enabled = 0.f;
  float length = 2.f;  // 60 x 2^this samples
  float thickness = 0.005f;
  float contrast = 4.f;
  float edge_threshold = 0.02f;
  float hard_samples = 4.f;
  float fade_samples = 8.f;
  float ignore_edges = 0.f;
  float precision_offset = 0.f;
  float sample_along_ray = 0.f;
  float softness = 0.f;  // pixels
  float debug_view = 0.f;
  float mirror_edges = 0.f;
  float foliage_light = 0.f;  // Attila's (graphics_page.hpp)
  // Softer Away from the Caster (degrees of the sun's disk), Light Through Banners (the sun's share), Coloured Shadows,
  // Torch and Fire Shadows (Off, 4, 8, 16, 32 lights, All) and their range (metres from the camera, 0 any).
  float distance_softness = 0.f;
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Without their rows, off: the pass that lets the sun through never meets a banner in this game.
  float banner_light = 0.f;
  float coloured = 0.f;
#else
  float banner_light = 0.35f;
  float coloured = 1.f;
#endif
  float torches = 0.f;
  float torch_range = 0.f;
  float resolution = 0.f;  // Full, 3/4, 1/2, 1/4
  float precise = 0.f;
};

struct AaSliders {
  float method = 0.f;   // 0 off, 1 SMAA, 2 CMAA2, 3 SMAA T2x, 4 TAA, 5 DLAA
  float quality = 2.f;  // low to ultra
  float extra_sharpness = 0.f;
  float taa_strength = 0.9f;
  float taa_motion = 0.f;  // Attila's (graphics_page.hpp): TAA's: the camera's motion, or the objects' own too
  float sharpening = 0.25f;
  float fsr_sharpness = 0.f;  // FSR's RCAS, 0-1 (0: off)
  float dlss_sharpness = 0.f;  // DLSS's, 0-1 (0: off), Attila's (graphics_page.hpp)
  // DLSS's place and colour: 0 before the tone mapper (where the game's readers of the scene are installed, else as 1), 1 after
  // it, linear, 2 after it, square root (the games without Attila's row, graphics_page.hpp).
  float dlss_input = 2.f;
  float dlaa_preset = 2.f;  // K, M, L, NVIDIA's for the mode
  float dlss_mode = 0.f;       // DLAA's scale: DLSS_MODE_SCALES, then CUSTOM_MODE (render_scale), AUTO_MODE
  float render_scale = 100.f;  // Custom, in percent (below 100: DLSS)
  float effects_at_output = 1.f;   // DLSS: the effects keep their 100% detail (their resolutions follow the render scale)
  float ray_reconstruction = 0.f;  // DLAA's: off (a game without the row: Rome Remastered), NVIDIA's default preset, F
  float reflection_distance_hint = 1.f;  // Ray Reconstruction's: the far distance without RT reflections
  float before_tone_map = 1.f;     // the upscaler before the tone mapper, where the game's readers of the scene are installed
  float frame_generation = 0.f;    // DLAA's: off, 2x-6x, Dynamic
  float frame_backend = 1.f;       // Attila's (graphics_page.hpp): frame generation's: Auto, DLSS, FSR, XeSS
  float reflex = 0.f;              // NVIDIA Reflex: off, on, on + boost (frame generation: always on)
  float frame_limit = 0.f;         // Reflex's limit, frames per second (0: off)
  float frame_preset = 0.f;        // frame generation's: the driver's, A, B, C
  float hud_recomposition = 1.f;   // frame generation's: the UI laid over the generated frames
  float hud_recomposition_xess = 0.f;  // XeSS's own: off as Intel ships it (XeSS-FG guide "Recommendations for UI Handling")
  float hud_layer = 0.f;           // frame generation's, Attila 64's: the HUD's own opacity (graphics_page.hpp)
  float hud_layer_opacity = 1.f;   // and which: as the game's draws left it, or as it holds in the shown picture
  float frame_debug_view = 0.f;    // frame generation's: off, the HUD-less image, the UI layer
  float texture_lod_bias = 2.f;    // DLSS's: off, matched, sharper, sharpest
  float object_motion = 1.f;       // DLAA's: units', props' and cloth's own motion
  float debug_view = 0.f;          // DLAA's: off, motion vectors, object motion, no camera motion, warp error
};

inline screen_space_shadows::Settings SssSettings(const SssSliders& sliders) {
  return {
      .enabled = (sliders.enabled != 0.f),
      .samples = static_cast<float>(60 << std::clamp(static_cast<int>(sliders.length), 0, 5)),
      .thickness = sliders.thickness,
      .contrast = sliders.contrast,
      .edge_threshold = sliders.edge_threshold,
      .hard_samples = sliders.hard_samples,
      .fade_samples = sliders.fade_samples,
      .ignore_edges = (sliders.ignore_edges != 0.f),
      .precision_offset = (sliders.precision_offset != 0.f),
      .sample_along_ray = (sliders.sample_along_ray != 0.f),
      // Effects at Output Resolution: as soft on screen as at 100% (the nearest whole pixel, 0 off).
      .softness = std::round(sliders.softness * frame_history::effect_share.load(std::memory_order_relaxed)),
      .debug_view = static_cast<int>(sliders.debug_view),
      .mirror_edges = (sliders.mirror_edges != 0.f),
      .foliage_light = sliders.foliage_light,
      .sun_disk = sliders.distance_softness,
      .thin_light = sliders.banner_light,
      .coloured = (sliders.coloured != 0.f),
      .lights_every = (sliders.torches >= 5.f),
      .lights = std::array<uint32_t, 6>{0u, 4u, 8u, 16u, 32u, 32u}[std::clamp(static_cast<int>(sliders.torches), 0, 5)],
      .light_range = sliders.torch_range,
      .resolution = std::array<float, 4>{1.f, 0.75f, 0.5f, 0.25f}[std::clamp(static_cast<int>(sliders.resolution), 0, 3)],
      .precise = (sliders.precise != 0.f),
  };
}

// DLSS's modes, as Tales of Arise's and Shogun 2's: DLAA (100%), Ultra Quality, Quality, Balanced, Performance, Ultra
// Performance; then Custom, then Auto (upscaler_feed.hpp AutoMode; the last, so that no saved value changes its meaning).
// NVIDIA's shares, rounded [NV: DLSS Programming Guide 310.9.16 3.2.1]: where the upscaler runs before the tone mapper,
// NGX's own sizes of the modes are drawn instead (DLSS_MODE_SIZES). Ultra Quality where NGX has no size for it, and Custom:
// player choices [OURS: kept, ATN 12-19, 12-20].
constexpr std::array<float, 6> DLSS_MODE_SCALES = {
    upscaler_feed::MODE_SHARES[dlaa_bridge::RENDER_SIZES_DLAA],
    0.77f,
    upscaler_feed::MODE_SHARES[dlaa_bridge::RENDER_SIZES_QUALITY],
    upscaler_feed::MODE_SHARES[dlaa_bridge::RENDER_SIZES_BALANCED],
    upscaler_feed::MODE_SHARES[dlaa_bridge::RENDER_SIZES_PERFORMANCE],
    upscaler_feed::MODE_SHARES[dlaa_bridge::RENDER_SIZES_ULTRA_PERFORMANCE],
};
// The modes NGX is asked the sizes of, in DLSS_MODE_SCALES' order.
constexpr std::array<dlaa_bridge::RenderSizesMode, DLSS_MODE_SCALES.size()> DLSS_MODE_SIZES = {
    dlaa_bridge::RENDER_SIZES_DLAA, dlaa_bridge::RENDER_SIZES_ULTRA_QUALITY, dlaa_bridge::RENDER_SIZES_QUALITY,
    dlaa_bridge::RENDER_SIZES_BALANCED, dlaa_bridge::RENDER_SIZES_PERFORMANCE, dlaa_bridge::RENDER_SIZES_ULTRA_PERFORMANCE};
constexpr size_t CUSTOM_MODE = DLSS_MODE_SCALES.size();
constexpr size_t AUTO_MODE = CUSTOM_MODE + 1;
// Balanced: the torch shadows' light forms from their timed Length there (screen_space_lights.hpp).
static_assert(DLSS_MODE_SCALES[3] == screen_space_lights::internal::BALANCED_SHARE);
constexpr int MIN_CUSTOM_SCALE = 1;  // Custom's lowest (whole at 1% in Warhammer III).

// An upscaler in the helper: DLSS, FSR or XeSS (only Attila's list has more than DLSS).
inline bool Upscaling(const AaSliders& sliders) { return sliders.method >= 5.f; }

// DLSS with Ray Reconstruction chosen: its own rows are shown. Whether it denoises now: dlaa_bridge::bridge.reconstructing (chosen, it does
// not where nothing is ray-traced, its DLL is missing or refused it, or FSR runs in DLSS's place). Not where DLSS could not start.
inline bool Reconstructing(const AaSliders& sliders) {
  return sliders.method == 5.f && sliders.ray_reconstruction != 0.f && !dlaa_bridge::DlssRefused();
}

// The mode that runs, a place in DLSS_MODE_SCALES or CUSTOM_MODE: Auto's by the display's size.
inline size_t DlssMode(const AaSliders& sliders) {
  const auto mode = static_cast<size_t>(std::clamp(sliders.dlss_mode, 0.f, static_cast<float>(AUTO_MODE)));
  if (mode != AUTO_MODE) return mode;
  const auto [width, height] = anti_aliasing::DisplaySize();
  return static_cast<size_t>(std::ranges::find(DLSS_MODE_SIZES, upscaler_feed::AutoMode(width, height)) - DLSS_MODE_SIZES.begin());
}

inline float RenderScale(const AaSliders& sliders) {
  const size_t mode = DlssMode(sliders);
  return (mode < DLSS_MODE_SCALES.size()) ? DLSS_MODE_SCALES[mode] : std::clamp(sliders.render_scale, 1.f, 100.f) / 100.f;
}

// The share of the display the game draws at, where the game owns its scale (Warhammer III, Rome Remastered: told before their settings
// are read); 0: the rows' own.
inline std::atomic<float> game_render_scale = 0.f;

inline anti_aliasing::Settings AaSettings(const AaSliders& sliders) {
  // DLSS could not start on this GPU (no nvngx_dlss.dll, NGX, the driver: until the game restarts) or was refused a feature (until this
  // choice changes): FSR in its place, not saved, so DLSS comes back once it can.
  const float game_scale = game_render_scale.load(std::memory_order_relaxed);
  const bool refused = dlaa_bridge::DlssRefused({.upscaler = static_cast<uint32_t>(sliders.method),
                                                 .ray_reconstruction = static_cast<uint32_t>(sliders.ray_reconstruction),
                                                 .preset = static_cast<uint32_t>(sliders.dlaa_preset),
                                                 .quality = (game_scale > 0.f ? game_scale : RenderScale(sliders))});
  const bool dlss_refused = refused && sliders.method == 5.f;
  const size_t mode = DlssMode(sliders);
  return {
      .method = (dlss_refused ? twattila::anti_aliasing::Method::FSR
                              : static_cast<twattila::anti_aliasing::Method>(std::clamp(static_cast<int>(sliders.method), 0, 7))),
      .quality = static_cast<int>(sliders.quality),
      .extra_sharpness = (sliders.extra_sharpness != 0.f),
      .history_weight = sliders.taa_strength,
      .sharpening = sliders.sharpening,
      .fsr_sharpness = std::clamp(sliders.fsr_sharpness, 0.f, 1.f),
      .dlss_sharpness = std::clamp(sliders.dlss_sharpness, 0.f, 1.f),
      // NVIDIA's: NGX picks it by the mode [NV: DLSS Programming Guide 310.9.16 3.12.1]; the rules that read the preset take
      // the one the guide names for the mode (upscaler_feed.hpp NamedPreset).
      .dlaa_preset = std::array<uint32_t, 4>{upscaler_feed::PRESET_K, upscaler_feed::PRESET_M, upscaler_feed::PRESET_L,
                                             upscaler_feed::PRESET_DEFAULT}[std::clamp(static_cast<int>(sliders.dlaa_preset), 0, 3)],
      .render_scale = RenderScale(sliders),
      .effects_at_output = (sliders.effects_at_output != 0.f),
      .ray_reconstruction = sliders.method == 5.f && sliders.ray_reconstruction != 0.f && !dlss_refused,
      // NVSDK_NGX_RayReconstruction_Hint_Render_Preset Default, F.
      .ray_reconstruction_preset = std::array<uint32_t, 3>{0u, 0u, 6u}[std::clamp(static_cast<int>(sliders.ray_reconstruction), 0, 2)],
      .reflection_distance_hint = (sliders.reflection_distance_hint != 0.f),
      .before_tone_map = (sliders.before_tone_map != 0.f && (sliders.method != 5.f || dlss_refused || sliders.dlss_input == 0.f)),
      .tone_mapped_root = (sliders.dlss_input == 2.f),
      .dlss_mode = (sliders.method == 5.f && !dlss_refused && mode < DLSS_MODE_SIZES.size()) ? std::optional(DLSS_MODE_SIZES[mode]) : std::nullopt,
      // 2-6 frames shown per rendered frame, 1 Dynamic (frame_generation.hpp), 0 off (also under the game's MSAA: no upscaler).
      .frame_generation = (anti_aliasing::GameMsaa()        ? 0u
                           : sliders.frame_generation >= 6.f ? 1u
                           : sliders.frame_generation >= 1.f ? static_cast<uint32_t>(sliders.frame_generation) + 1u
                                                             : 0u),
      .frame_backend = std::array<uint32_t, 4>{dlaa_bridge::FG_BACKEND_AUTO, dlaa_bridge::FG_BACKEND_DLSS, dlaa_bridge::FG_BACKEND_FSR,
                                               dlaa_bridge::FG_BACKEND_XESS}[std::clamp(static_cast<int>(sliders.frame_backend), 0, 3)],
      .reflex = static_cast<uint32_t>(std::clamp(sliders.reflex, 0.f, 2.f)),
      .frame_limit = reflex::FrameLimit(sliders.frame_limit),
      .frame_preset = static_cast<uint32_t>(std::clamp(sliders.frame_preset, 0.f, 3.f)),
      .hud_recomposition = ((dlaa_bridge::FrameGenerationBackend() == dlaa_bridge::FG_BACKEND_XESS ? sliders.hud_recomposition_xess : sliders.hud_recomposition) != 0.f),
      // DLSS lays a HUD over with HUD Recomposition on alone; FSR's way has no such row.
      .hud_layer = sliders.hud_layer != 0.f && (sliders.hud_recomposition != 0.f || dlaa_bridge::FrameGenerationBackend() == dlaa_bridge::FG_BACKEND_FSR),
      .hud_layer_shown = sliders.hud_layer_opacity != 0.f,
      .frame_debug_view = static_cast<uint32_t>(std::clamp(sliders.frame_debug_view, 0.f, 2.f)),
      .texture_lod_bias = std::clamp(static_cast<int>(sliders.texture_lod_bias), 0, 3),
      .object_motion = ((sliders.method == 4.f ? sliders.taa_motion : sliders.object_motion) != 0.f),
      .debug_view = static_cast<uint32_t>(std::clamp(sliders.debug_view, 0.f, 4.f)),
  };
}

// Whether NVIDIA has a size for this mode here, where its sizes are drawn [NV: DLSS Programming Guide 310.9.16 3.2.1: a mode
// without one is not offered]; true while they are not known, and for Ultra Quality and Custom (player choices).
inline bool OffersMode(const AaSliders& sliders, size_t mode) {
  if (sliders.method != 5.f || mode >= DLSS_MODE_SIZES.size() || DLSS_MODE_SIZES[mode] == dlaa_bridge::RENDER_SIZES_ULTRA_QUALITY) return true;
  // The model that runs: Ray Reconstruction is chosen by default and rests while nothing is ray-traced.
  const auto sizes = dlaa_bridge::NgxRenderSizes((dlaa_bridge::bridge.reconstructing ? dlaa_bridge::RENDER_SIZES_RR : dlaa_bridge::RENDER_SIZES_DLSS),
                                                 anti_aliasing::DisplaySize());
  return !sizes || (*sizes)[DLSS_MODE_SIZES[mode]].width != 0;
}

// Screen-Space Shadows' settings, an empty line before them (after the GI, ATN); Bend's options after its own defaults.
// `unit_banners_only`: of the cloth InstallThin knows, the game draws the unit banners alone, which count with Light Through All Banners.
inline void AppendSss(std::vector<renodx::utils::settings::Setting*>* settings, SssSliders* sliders, [[maybe_unused]] bool unit_banners_only = false) {
  const auto sss_enabled = [sliders] { return sliders->enabled != 0.f; };
  const auto sss_toggle = [&](const std::string& key, float* binding, const std::string& label,
                              const std::string& tooltip) {
    return new renodx::utils::settings::Setting{
        .key = key,
        .binding = binding,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = label,
        .section = SSS_SECTION,
        .tooltip = tooltip,
        .labels = {"Off", "On"},
        .is_enabled = sss_enabled,
    };
  };
  settings->insert(settings->end(), {
                                        new renodx::utils::settings::Setting{
                                            .value_type = renodx::utils::settings::SettingValueType::TEXT,
                                            .label = "",
                                            .section = twattila::lighting_settings::GI_SECTION,
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadows",
                                            .binding = &sliders->enabled,
                                            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                                            .default_value = 0.f,
                                            .label = "Screen-Space Shadows",
                                            .section = SSS_SECTION,
                                            .tooltip = "Fine sun shadows from what is on screen (Bend Studio's): soldiers, weapons, grass and small\n"
                                                       "details get contact shadows the shadow map is too coarse for. Needs in-game shadows.",
                                            .labels = {"Off", "On"},
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsLength",
                                            .binding = &sliders->length,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 2.f,
                                            .label = "Length",
                                            .section = SSS_SECTION,
                                            .tooltip = "How far the shadows reach, in screen pixels. Longer: heavier.",
                                            .labels = {"60", "120", "240", "480", "960", "1920"},
                                            .is_enabled = sss_enabled,
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsThickness",
                                            .binding = &sliders->thickness,
                                            .default_value = 0.005f,
                                            .label = "Thickness",
                                            .section = SSS_SECTION,
                                            .tooltip = "How thick objects are taken to be. Lower: thinner shadows, light gets behind things;\n"
                                                       "higher: fuller shadows, more halo-like shading behind objects.",
                                            .min = 0.001f,
                                            .max = 0.05f,
                                            .format = "%.3f",
                                            .is_enabled = sss_enabled,
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsSoftness",
                                            .binding = &sliders->softness,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 0.f,
                                            .label = "Softness",
                                            .section = SSS_SECTION,
                                            // Softer's PCSS form (Attila's) takes it as its least penumbra, across the light.
                                            .tooltip = std::string("Smooths the shadows' edges along surfaces, never across objects. Almost free.")
                                                       + (screen_space_shadows::SOFT_READS_SUN
                                                              ? "\nWith Softer Away from the Caster on: its least softness, measured across the sun's light."
                                                              : ""),
                                            .labels = {"Off", "1 px", "2 px", "3 px"},
                                            .is_enabled = sss_enabled,
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsDistanceSoftness",
                                            .binding = &sliders->distance_softness,
                                            .default_value = 0.f,
                                            .label = "Softer Away from the Caster (Experimental)",
                                            .section = SSS_SECTION,
                                            .tooltip = "Shadows sharp where things touch the ground, softer farther from them, as under the sun.\n"
                                                       "The sun's size in degrees. 0: off. You only see it with a long Length (960 or more).",
                                            .min = 0.f,
                                            .max = 2.f,
                                            .format = "%.2f",
                                            .is_enabled = sss_enabled,
                                        },
#if !defined(RENODX_TW_TRACED_GI_FORM)
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsBannerLight",
                                            .binding = &sliders->banner_light,
                                            .default_value = 0.35f,
                                            .label = "Light Through Banners",
                                            .section = SSS_SECTION,
                                            .tooltip = (unit_banners_only
                                                            ? "How much sun comes through the shadows unit banners cast: they are thin cloth. 0: off.\n"
                                                              "Needs Light Through All Banners."
                                                            : "How much sun comes through the shadows banners, flags and tents cast: they are\n"
                                                              "thin cloth. 0: off."),
                                            .min = 0.f,
                                            .max = 1.f,
                                            .format = "%.2f",
                                            .is_enabled = sss_enabled,
                                            .is_visible = [] { return screen_space_shadows::thin_installed; },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsColoured",
                                            .binding = &sliders->coloured,
                                            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                                            .default_value = 1.f,
                                            .label = "Coloured Shadows",
                                            .section = SSS_SECTION,
                                            .tooltip = (unit_banners_only ? "The sun through unit banners takes their colour.\nNeeds Light Through All Banners."
                                                                          : "The sun through banners takes their colour."),
                                            .labels = {"Off", "On"},
                                            .is_enabled = [sliders] { return sliders->enabled != 0.f && sliders->banner_light > 0.f; },
                                            .is_visible = [] { return screen_space_shadows::thin_installed; },
                                        },
#endif
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsTorches",
                                            .binding = &sliders->torches,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 0.f,
                                            .label = "Torch and Fire Shadows (Experimental)",
                                            .section = SSS_SECTION,
                                            .tooltip = (screen_space_lights::EVERY_LIGHT
                                                            ? "Torches, fires and burning buildings cast shadows of what is on screen, for this many\n"
                                                              "of the nearest and brightest. More: heavier.\n"
                                                              "All: every other torch too, with a short shadow."
                                                            : "Torches, fires and burning buildings cast shadows of what is on screen, for this many\n"
                                                              "of the nearest and brightest. More: heavier."),
                                            .labels = (screen_space_lights::EVERY_LIGHT ? std::vector<std::string>{"Off", "4", "8", "16", "32", "All"}
                                                                                        : std::vector<std::string>{"Off", "4", "8", "16", "32"}),
                                            .is_enabled = sss_enabled,
                                            .is_visible = [] { return screen_space_lights::installed; },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsTorchRange",
                                            .binding = &sliders->torch_range,
                                            .default_value = 0.f,
                                            .label = "Torch and Fire Shadow Range (Experimental)",
                                            .section = SSS_SECTION,
                                            .tooltip = "Only torches and fires this close to the camera cast shadows; the count goes to the\n"
                                                       "nearer ones. 0 m: any distance.",
                                            .min = 0.f,
                                            .max = 500.f,
                                            .format = "%.0f m",
                                            .is_enabled = [sliders] { return sliders->enabled != 0.f && sliders->torches != 0.f; },
                                            .is_visible = [] { return screen_space_lights::installed; },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsResolution",
                                            .binding = &sliders->resolution,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 0.f,
                                            .label = "Resolution (Experimental)",
                                            .section = SSS_SECTION,
                                            .tooltip = "Traces the sun's shadows at a lower resolution. Lower: faster, softer;\n"
                                                       "grass and thin things may lose their shadows.",
                                            .labels = {"Full", "3/4", "1/2", "1/4"},
                                            .is_enabled = sss_enabled,
                                            .is_visible = [] { return screen_space_shadows::installed; },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsContrast",
                                            .binding = &sliders->contrast,
                                            .default_value = 4.f,
                                            .label = "Contrast",
                                            .section = SSS_SECTION,
                                            .tooltip = "How quickly a pixel goes from lit to fully shadowed. Higher: harder, darker shadows.",
                                            .min = 1.f,
                                            .max = 16.f,
                                            .format = "%.1f",
                                            .is_enabled = sss_enabled,
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsHardSamples",
                                            .binding = &sliders->hard_samples,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 1.f,
                                            .label = "Hard Shadow Samples",
                                            .section = SSS_SECTION,
                                            .tooltip = "The samples next to each pixel that shadow it fully on their own: crisp contact shadows.\n"
                                                       "Higher: darker, harder near contacts.",
                                            .labels = {"0", "4", "8", "16", "32"},
                                            .is_enabled = sss_enabled,
                                            .parse = [](float index) { return (index < 0.5f) ? 0.f : 4.f * std::exp2(index - 1.f); },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsFadeSamples",
                                            .binding = &sliders->fade_samples,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 1.f,
                                            .label = "Fade-Out Samples",
                                            .section = SSS_SECTION,
                                            .tooltip = "The last samples, which fade the shadow out. Higher: softer shadow ends.",
                                            .labels = {"4", "8", "16", "32", "64"},
                                            .is_enabled = sss_enabled,
                                            .parse = [](float index) { return 4.f * std::exp2(index); },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsEdgeThreshold",
                                            .binding = &sliders->edge_threshold,
                                            .default_value = 0.02f,
                                            .label = "Edge Threshold",
                                            .section = SSS_SECTION,
                                            .tooltip = "A depth jump bigger than this is an edge (not smoothed across).\n"
                                                       "Lower: sharper silhouettes; higher: smoother, may bleed.",
                                            .min = 0.001f,
                                            .max = 0.2f,
                                            .format = "%.3f",
                                            .is_enabled = sss_enabled,
                                        },
                                        sss_toggle("ScreenSpaceShadowsIgnoreEdges", &sliders->ignore_edges, "Ignore Edge Pixels",
                                                   "Edge pixels cast no shadow: fewer stripes on flat ground under a low sun;\n"
                                                   "thinner shadows from leaves."),
                                        sss_toggle("ScreenSpaceShadowsPrecisionOffset", &sliders->precision_offset, "Precision Offset",
                                                   "A small offset for the depth buffer's precision: fewer speckles, slightly shorter shadows."),
                                        sss_toggle("ScreenSpaceShadowsAlongRay", &sliders->sample_along_ray, "Sample Along the Ray",
                                                   "Reads the depth along the shadow's ray instead of at pixel centres: better on grazing\n"
                                                   "surfaces, can be more jagged elsewhere."),
#if !defined(RENODX_TW_TRACED_GI_FORM)
                                        sss_toggle("ScreenSpaceShadowsMirrorEdges", &sliders->mirror_edges, "Mirror Screen Edges",
                                                   "Near the screen's edges, shadows from what lies past them are guessed from what is just\n"
                                                   "inside (the grass goes on). Off: no shadows there when they would come from off screen."),
#endif
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsPrecise",
                                            .binding = &sliders->precise,
                                            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                                            .default_value = 0.f,
                                            .label = "Precise",
                                            .section = SSS_SECTION,
                                            .tooltip = "Try On if contact shadows flicker or show specks. A little slower.",
                                            .labels = {"Off", "On"},
                                            .is_enabled = sss_enabled,
                                            .is_visible = [] { return screen_space_shadows::PRECISE_FORMS; },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "ScreenSpaceShadowsDebugView",
                                            .binding = &sliders->debug_view,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 0.f,
                                            .label = "Debug View",
                                            .section = SSS_SECTION,
                                            .tooltip = "Shows only the screen-space shadows (black: shadowed).\n"
                                                       "Screen Edge: red where a shadow would come from past the screen's edge (it cannot).",
                                            .labels = {"Off", "Shadows", "Shadows + Screen Edge"},
                                            .is_enabled = sss_enabled,
                                        },
                                        new renodx::utils::settings::Setting{
                                            .value_type = renodx::utils::settings::SettingValueType::TEXT,
                                            .label = "",
                                            .section = SSS_SECTION,
                                        },
                                    });
}

// Anti-Aliasing's settings (SMAA, CMAA2, SMAA T2x, TAA).
// `render_scale`: the game's camera layout is known to work with DLSS's render scale (Attila); `ray_reconstruction`:
// its G-buffer is the one aa_rr_guides reads (Attila's); `motion_view`: without render_scale, the DLSS Debug View row
// alone with its Motion Vectors view (a game owning its scale, without object motion: Rome Remastered).
inline void AppendAa(std::vector<renodx::utils::settings::Setting*>* settings, AaSliders* sliders, bool render_scale = false,
                     bool ray_reconstruction = false, bool motion_view = false) {
  settings->insert(settings->end(), {
                                        new renodx::utils::settings::Setting{
                                            .key = "AntiAliasing",
                                            .binding = &sliders->method,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 0.f,
                                            .label = "Anti-Aliasing",
                                            .section = AA_SECTION,
                                            .tooltip = "Smooths jagged edges. Turn the in-game anti-aliasing off.\n"
                                                       "SMAA: catches more edges. CMAA2: sharper, keeps more fine detail.\n"
                                                       "SMAA T2x: SMAA with two frames blended. TAA: blends frames, best on grass, softer.\n"
                                                       "DLAA: NVIDIA's (RTX); needs renodx-tw-dlaa64.exe and nvngx_dlss.dll in the game folder.",
                                            .labels = {"Off", "SMAA", "CMAA2", "SMAA T2x", "TAA", "DLAA"},
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "AntiAliasingQuality",
                                            .binding = &sliders->quality,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 2.f,
                                            .label = "Quality",
                                            .section = AA_SECTION,
                                            .tooltip = "Higher: finds fainter edges, a little heavier.",
                                            .labels = {"Low", "Medium", "High", "Ultra"},
                                            .is_enabled = [sliders] { return sliders->method == 1.f || sliders->method == 2.f || sliders->method == 3.f; },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "AntiAliasingExtraSharpness",
                                            .binding = &sliders->extra_sharpness,
                                            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                                            .default_value = 0.f,
                                            .label = "Extra Sharpness (CMAA2)",
                                            .section = AA_SECTION,
                                            .tooltip = "CMAA2 keeps even more fine detail and text sharp, smoothing a little less.",
                                            .labels = {"Off", "On"},
                                            .is_enabled = [sliders] { return sliders->method == 2.f; },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "AntiAliasingTaaStrength",
                                            .binding = &sliders->taa_strength,
                                            .default_value = 0.9f,
                                            .label = "TAA Strength",
                                            .section = AA_SECTION,
                                            .tooltip = "Higher: smoother edges and grass, more blur and trails in motion.",
                                            .min = 0.5f,
                                            .max = 0.97f,
                                            .format = "%.2f",
                                            .is_enabled = [sliders] { return sliders->method == 4.f; },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "AntiAliasingSharpening",
                                            .binding = &sliders->sharpening,
                                            .default_value = 0.25f,
                                            .label = "Sharpening (TAA, SMAA T2x)",
                                            .section = AA_SECTION,
                                            .tooltip = "Sharpens the blended image.",
                                            .max = 1.f,
                                            .format = "%.2f",
                                            .is_enabled = [sliders] { return sliders->method == 3.f || sliders->method == 4.f; },
                                        },
                                        // Its own row at 0: the TAA row's 0.25 default would sharpen every AMD and Intel player.
                                        new renodx::utils::settings::Setting{
                                            .key = "AntiAliasingFsrSharpening",
                                            .binding = &sliders->fsr_sharpness,
                                            .default_value = 0.f,
                                            .label = "FSR Sharpening",
                                            .section = AA_SECTION,
                                            .tooltip = "Sharpens FSR's image (0: off).",
                                            .max = 1.f,
                                            .format = "%.2f",
                                            // FSR chosen, or running in DLSS's place (AaSettings).
                                            .is_visible = [sliders] { return AaSettings(*sliders).method == anti_aliasing::Method::FSR; },
                                        },
                                        // [OURS: L by default, ATN 12-18. NVIDIA (DLSS Programming Guide 310.9.16 3.12) gives
                                        // each mode its own, the last entry here.]
                                        new renodx::utils::settings::Setting{
                                            .key = "AntiAliasingDlaaPreset",
                                            .binding = &sliders->dlaa_preset,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 2.f,
                                            .label = "DLSS Preset",
                                            .section = AA_SECTION,
                                            .tooltip = "NVIDIA's models: K the first transformer, M the second, L the sharpest (default).\n"
                                                       "NVIDIA's: K at DLAA, Quality and Balanced, M at Performance, L at Ultra Performance.",
                                            .labels = {"K", "M", "L", "NVIDIA's"},
                                            .is_enabled = [sliders] { return sliders->method == 5.f; },
                                        },
                                    });
  if (render_scale) {
    settings->push_back(new renodx::utils::settings::Setting{
        .key = "AntiAliasingDlssMode",
        .binding = &sliders->dlss_mode,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "DLSS Mode (Experimental)",
        .section = AA_SECTION,
        .tooltip = "DLAA: the game at your resolution. The others draw it smaller and DLSS upscales it (faster).",
        // A slider's labels are formats: the sign twice.
        .labels = {"DLAA (100%%)", "Ultra Quality (77%%)", "Quality (66.7%%)", "Balanced (58%%)", "Performance (50%%)",
                   "Ultra Performance (33.3%%)", "Custom"},
        .is_enabled = [sliders] { return Upscaling(*sliders); },
    });
    settings->push_back(new renodx::utils::settings::Setting{
        .key = "AntiAliasingRenderScale",
        .binding = &sliders->render_scale,
        .default_value = 50.f,
        .label = "Custom Render Scale",
        .section = AA_SECTION,
        .tooltip = "The size DLSS draws the game at (100%: DLAA). Below 33% NVIDIA's own modes end.",
        .min = 1.f,
        .max = 100.f,
        .format = "%.0f%%",
        .is_enabled = [sliders] { return Upscaling(*sliders); },
        .is_visible = [sliders] { return DlssMode(*sliders) == CUSTOM_MODE; },
    });
  }
  // `motion_view`: the games whose own Resolution Scale the bias follows (graphics_page.hpp lod_bias_at_game_scale).
  if (render_scale || motion_view) {
    // Sharper is NVIDIA's bias, -1 at 100% too (DLSS Programming Guide 310.9.16 3.5). [OURS: the other steps, player choices.]
    settings->push_back(new renodx::utils::settings::Setting{
        .key = "AntiAliasingTextureLodBias",
        .binding = &sliders->texture_lod_bias,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 2.f,
        .label = "Texture LOD Bias",
        .section = AA_SECTION,
        .tooltip = "How sharp textures are while DLSS runs. Matched: as sharp as at your display's resolution without it.\n"
                   "Sharper: one step more, NVIDIA's advice. Sharpest: two (more detail, can shimmer).",
        .labels = {"Off (the game's own)", "Matched", "Sharper", "Sharpest"},
        .is_enabled = [sliders] { return Upscaling(*sliders); },
    });
  }
  if (render_scale) {
    settings->push_back(new renodx::utils::settings::Setting{
        .key = "AntiAliasingEffectsAtOutput",
        .binding = &sliders->effects_at_output,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Effects at Output Resolution (Recommended)",
        .section = AA_SECTION,
        .tooltip = "While DLSS renders below 100%, ambient occlusion, Light Bounce, reflections and shadow softness\n"
                   "keep their 100% detail. Looks better, can cost some performance.",
        .labels = {"Off", "On"},
        .is_enabled = [sliders] { return Upscaling(*sliders) && RenderScale(*sliders) < 1.f; },
    });
    settings->push_back(new renodx::utils::settings::Setting{
        .key = "AntiAliasingObjectMotion",
        .binding = &sliders->object_motion,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Object Motion Vectors",
        .section = AA_SECTION,
        .tooltip = "Soldiers, props and cloth tell DLSS how they move: sharper while they move.\n"
                   "Off: faster with many soldiers on screen (they can smear a little when moving).",
        .labels = {"Off", "On"},
        .is_enabled = [sliders] { return Upscaling(*sliders); },
    });
  }
  if (render_scale || motion_view) {
    settings->push_back(new renodx::utils::settings::Setting{
        .key = "AntiAliasingDebugView",
        .binding = &sliders->debug_view,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "DLSS Debug View",
        .section = AA_SECTION,
        .tooltip = render_scale ? "Motion Vectors: the motion DLSS gets (colour: direction, brighter: faster).\n"
                                  "Object Motion: the soldiers', props' and cloth's own (grey: still, yellow: drawn twice, red: hidden).\n"
                                  "No Camera Motion: DLSS gets the objects' motion alone.\n"
                                  "Warp Error: where last frame, moved along the motion, misses this one (orange)."
                                : "Motion Vectors: the motion DLSS gets (colour: direction, brighter: faster).",
        .labels = render_scale ? std::vector<std::string>{"Off", "Motion Vectors", "Object Motion", "No Camera Motion", "Warp Error"}
                               : std::vector<std::string>{"Off", "Motion Vectors"},
        .is_enabled = [sliders] { return Upscaling(*sliders); },
    });
  }
  if (ray_reconstruction) {
    // On by default and running only while something is ray-traced [NV: RTX UI Developer Guidelines, "DLSS Ray Reconstruction": Auto;
    // dxvk-remix rtx_options.h:513] (ATN 2026-12-26: never off on a card that has it).
    // NVIDIA's advice is its default for every mode, the named ones for tests (DLSS-RR Integration Guide 310.9.16 3.13).
    // [OURS: F beside it, ATN 12-19. Values saved for the earlier longer list: settings_pages.hpp.]
    settings->push_back(new renodx::utils::settings::Setting{
        .key = "AntiAliasingRayReconstruction",
        .binding = &sliders->ray_reconstruction,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 1.f,
        .label = "Ray Reconstruction (Experimental)",
        .section = AA_SECTION,
        .tooltip = "NVIDIA's denoising DLAA / DLSS (Ray Reconstruction) in place of the usual one, while something is ray-traced.\n"
                   "Needs nvngx_dlssd.dll next to nvngx_dlss.dll.",
        .labels = {"Off", "NVIDIA's Default", "F"},
        .is_enabled = [sliders] { return sliders->method == 5.f; },
    });
    settings->push_back(new renodx::utils::settings::Setting{
        .key = "AntiAliasingReflectionDistanceHint",
        .binding = &sliders->reflection_distance_hint,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Reflection Distance Hint",
        .section = AA_SECTION,
        .tooltip = "Without ray-traced reflections: tells Ray Reconstruction how far away the things in reflections are.\n"
                   "Steadier water and metal reflections while the camera moves.",
        .labels = {"Off", "On"},
        .is_enabled = [sliders] { return sliders->method == 5.f && sliders->ray_reconstruction != 0.f; },
    });
    // Always On for players, the row hidden: every upscaler and RR belong before tone mapping (DLSS Programming Guide 3.1,
    // DLSS-RR integration guide 3.1). It acts only in a game whose readers of the lit scene are installed (anti_aliasing.hpp
    // InstallSceneReaders). Off stays a test step (RENODX_TW_SET; the key is RR's, the first that ran there).
    settings->push_back(new renodx::utils::settings::Setting{
        .key = "RayReconstructionBeforeToneMap",
        .binding = &sliders->before_tone_map,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Upscale Before Tone Mapping (Experimental)",
        .section = AA_SECTION,
        .tooltip = "DLSS, Ray Reconstruction, FSR and XeSS run on the scene's light before exposure, bloom and tone mapping\n"
                   "(NVIDIA's order). Can change dark areas.",
        .labels = {"Off", "On"},
        .is_visible = [] { return false; },
    });
  }
  // Frame generation (frame_generation.hpp: the helper presents).
  settings->insert(settings->end(), {
                                        new renodx::utils::settings::Setting{
                                            .key = "FrameGeneration",
                                            .binding = &sliders->frame_generation,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 0.f,
                                            .label = "Frame Generation (Experimental)",
                                            .section = AA_SECTION,
                                            .tooltip = "NVIDIA DLSS Frame Generation: frames shown per rendered frame. V-Sync works with it; off: less input lag.\n"
                                                       "2x: RTX 40 or newer. 3x to 6x and Dynamic (as many as the display's refresh rate or the limit takes): RTX 50;\n"
                                                       "on RTX 40 Dynamic runs as Auto: 2x, off by itself where the game is faster without.\n"
                                                       "Takes about 270 MB of video memory at 1080p, 490 at 1440p, 725 at 4K.\n"
                                                       "Needs DLAA, a windowed or borderless game,\n"
                                                       "and Streamline's files next to renodx-tw-dlaa64.exe.",
                                            .labels = {"Off", "2x", "3x", "4x", "5x", "6x", "Dynamic"},
                                            .is_enabled = [sliders] { return Upscaling(*sliders); },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "Reflex",
                                            .binding = &sliders->reflex,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            // On: NVIDIA's QA checklist (Streamline ProgrammingGuideReflex.md:239).
                                            .default_value = 1.f,
                                            .label = "NVIDIA Reflex",
                                            .section = AA_SECTION,
                                            .tooltip = "Less input lag on NVIDIA GPUs, with any anti-aliasing: each frame starts only as the GPU\n"
                                                       "needs it. Boost also keeps the GPU's clocks up. Always on with DLSS frame generation,\n"
                                                       "Xe Low Latency in its place with XeSS's.",
                                            .labels = {"Off", "On", "On + Boost"},
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "FrameGenerationFrameLimit",
                                            .binding = &sliders->frame_limit,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 0.f,
                                            .label = "Frame Rate Limit",
                                            .section = AA_SECTION,
                                            .tooltip = "Caps the rendered frame rate with NVIDIA Reflex (frame generation multiplies it). A cap\n"
                                                       "the game always reaches keeps the frame rate steady: less VRR flicker on OLED displays.\n"
                                                       "With DLSS's Dynamic: the frame rate shown, generated frames included.\n"
                                                       "0: off. The lowest cap is 20.",
                                            .min = 0.f,
                                            .max = 240.f,
                                            .format = "%d fps",
                                            .is_enabled = [sliders] { return dlaa_bridge::OnNvidia() || anti_lag::Paces() || (Upscaling(*sliders) && sliders->frame_generation != 0.f); },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "FrameGenerationHudRecomposition",
                                            .binding = &sliders->hud_recomposition,
                                            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                                            .default_value = 1.f,
                                            .label = "HUD Recomposition",
                                            .section = AA_SECTION,
                                            .tooltip = "Lays the HUD over the generated frames instead of warping it with the scene (no HUD smears).",
                                            .labels = {"Off", "On"},
                                            .is_enabled = [sliders] { return Upscaling(*sliders) && sliders->frame_generation != 0.f; },
                                            .is_visible = [] { return dlaa_bridge::FrameGenerationBackend() != dlaa_bridge::FG_BACKEND_XESS; },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "FrameGenerationHudRecompositionXess",
                                            .binding = &sliders->hud_recomposition_xess,
                                            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                                            .default_value = 0.f,
                                            .label = "HUD Recomposition",
                                            .section = AA_SECTION,
                                            .tooltip = "Off, as Intel recommends: XeSS moves the HUD with the picture, as smooth as the generated frames.\n"
                                                       "On: the HUD is laid over them unchanged: no smears, but markers move only with the rendered frames.",
                                            .labels = {"Off", "On"},
                                            .is_enabled = [sliders] { return Upscaling(*sliders) && sliders->frame_generation != 0.f; },
                                            .is_visible = [] { return dlaa_bridge::FrameGenerationBackend() == dlaa_bridge::FG_BACKEND_XESS; },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "FrameGenerationPreset",
                                            .binding = &sliders->frame_preset,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 0.f,
                                            .label = "Frame Generation Preset",
                                            .section = AA_SECTION,
                                            .tooltip = "NVIDIA's frame generation presets. Driver's: HUD Recomposition as set above.\n"
                                                       "A: HUD recomposition off (the HUD smears). B: HUD recomposition on.\n"
                                                       "C (Lite): lighter but lower quality, HUD recomposition off.\n"
                                                       "Saved in the NVIDIA driver profile of renodx-tw-dlaa64.exe; applies after restarting the game.",
                                            .labels = {"Driver's", "A", "B", "C"},
                                            .is_enabled = [sliders] { return Upscaling(*sliders) && sliders->frame_generation != 0.f; },
                                        },
                                        new renodx::utils::settings::Setting{
                                            .key = "FrameGenerationDebugView",
                                            .binding = &sliders->frame_debug_view,
                                            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                                            .default_value = 0.f,
                                            .label = "Frame Generation Debug View",
                                            .section = AA_SECTION,
                                            .tooltip = "What frame generation gets, shown while the ReShade menu is closed. HUD-less Image: the\n"
                                                       "picture without the HUD (any HUD left in it smears). UI Layer: the HUD laid over the\n"
                                                       "generated frames, in magenta (the rest moves).",
                                            .labels = {"Off", "HUD-less Image", "UI Layer"},
                                            .is_enabled = [sliders] { return Upscaling(*sliders) && sliders->frame_generation != 0.f; },
                                        },
                                    });
}

// The reflections' settings (ssr_hiz.hpp; the game's shader_injection: ssr_hierarchical) for its Graphics section:
// Reflection Method; with the resolve (shader_injection with ssr_rays: environment_specular_light's reflections),
// Reflection Denoiser (`denoiser`) and Reflection Rays. `nvidia`: the methods beside the game's are NVIDIA's (ssr_nvidia.hpp),
// which has neither of those two, and AMD's whole one (ssr_amd.hpp).
template <typename Injection>
inline std::vector<renodx::utils::settings::Setting*> SsrSettings(Injection* injection, float* denoiser = nullptr, bool nvidia = false) {
  std::vector<renodx::utils::settings::Setting*> settings = {
      new renodx::utils::settings::Setting{
          .key = "ssr_hierarchical",
          .binding = &injection->ssr_hierarchical,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 1.f,
          .label = "Reflection Method",
          .section = GRAPHICS_SECTION,
          .tooltip = (nvidia ? "NVIDIA: rough things reflect softly, smooth ones sharply. AMD FidelityFX: steadied over\n"
                               "frames. Game's: the original."
                             : "Hierarchical: exact reflections with no gaps, reaching across the screen, usually faster\n"
                               "(AMD FidelityFX's ray march). Game's: the original."),
          .labels = (nvidia ? std::vector<std::string>{"Game's", "NVIDIA", "AMD FidelityFX"} : std::vector<std::string>{"Game's", "Hierarchical"}),
      },
  };
  if constexpr (requires { injection->ssr_rays; }) {
    const auto hierarchical = [injection, method = (nvidia ? 2.f : 1.f)] { return injection->ssr_hierarchical == method; };
    settings.insert(settings.end(), {
        new renodx::utils::settings::Setting{
            .key = "SSRDenoiser",
            .binding = denoiser,
            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
            .default_value = 1.f,
            .label = "Reflection Denoiser",
            .section = GRAPHICS_SECTION,
            .tooltip = "Reflections steadied over frames (less flicker on water).",
            .labels = {"Off", "On"},
            .is_enabled = hierarchical,
        },
        new renodx::utils::settings::Setting{
            .key = "ssr_rays",
            .binding = &injection->ssr_rays,
            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
            .default_value = (nvidia ? 2.f : 0.f),  // AMD's own default: one sample in 2 x 2 pixels
            .label = "Reflection Rays",
            .section = GRAPHICS_SECTION,
            .tooltip = "Half / Quarter trace that share of the pixels each frame, the rest filled in\n"
                       "(faster, softer; best with the Denoiser).",
            .labels = {"Every Pixel", "Half", "Quarter"},
            .is_enabled = hierarchical,
        },
    });
  }
  return settings;
}

// The Rays row (0 every pixel, 1 half, 2 a quarter) as this frame traces. Effects at Output Resolution: the rays' share of pixels up
// by the render scale's steps per area (Quality traces Half where 100% traces Quarter). `reconstructing` (Ray Reconstruction denoises
// now): every pixel.
inline float ReflectionRays(float row, bool reconstructing) {
  return reconstructing ? 0.f : std::clamp(row - frame_history::EffectSteps(2.f), 0.f, 2.f);
}

// Every present: the reflections' settings and which pixels trace this frame (ssr_frame, 0-3).
// `nvidia`: SsrSettings', the hierarchical march stays off (the Rays row is AMD's: ReflectionRays). `reconstructing`
// (as ReflectionRays'): every pixel, its Rays row hidden; RR wants no checkerboard rendering (DLSS-RR integration guide p. 18, "practices to be avoided").
template <typename Injection>
inline void UpdateSsr(Injection* injection, float denoiser = 0.f, bool reconstructing = false, bool nvidia = false) {
  if constexpr (requires { injection->ssr_rays; }) {
    static uint64_t frame = 0;
    // Effects at Output Resolution also takes the game's reflection blur x the render share (ssr00 / ssr01).
    injection->ssr_traced = nvidia ? 0.f : ReflectionRays(injection->ssr_rays, reconstructing);
    injection->effects_share = frame_history::effect_share.load(std::memory_order_relaxed);
    ssr_hiz::Update(injection->ssr_hierarchical != 0.f && !nvidia, denoiser != 0.f, static_cast<int>(injection->ssr_traced));
    injection->ssr_frame = static_cast<float>(++frame % 4);
  } else {
    ssr_hiz::Update(injection->ssr_hierarchical != 0.f, false, 0);
  }
}

}  // namespace twattila::feature_settings
