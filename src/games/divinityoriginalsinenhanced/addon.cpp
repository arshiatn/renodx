/*
 * Copyright (C) 2024 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#define ImTextureID ImU64

#define RENODX_MODS_SWAPCHAIN_VERSION 2
#define DEBUG_LEVEL_0

#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../mods/shader.hpp"
#include "../../mods/swapchain.hpp"
#include "../../utils/log.hpp"
#include "../../utils/platform.hpp"
#include "../../utils/settings.hpp"
#include "../talesofarise_dlss/upscaling.hpp"
#include "../twattila/credits.hpp"
#include "../twattila/device_loss.hpp"
#include "../twattila/display_peak.hpp"
#include "../twattila/dlaa_bridge.hpp"
#include "../twattila/draw_dispatch.hpp"
#include "../twattila/feature_settings.hpp"
#include "../twattila/frame_generation.hpp"
#include "../twattila/frame_trace.hpp"
#include "../twattila/graphics_page.hpp"
#include "../twattila/output_encoding.hpp"
#include "../twattila/pass_timing.hpp"
#include "../twattila/psycho35_settings.hpp"
#include "../twattila/reflex.hpp"
#include "../twattila/rt_core.hpp"
#include "../twattila/rt_scene.hpp"
#include "../twattila/test_hooks.hpp"
#include "../twattila/texture_lod_bias.hpp"
#include "../twattila/upscaler_feed.hpp"
#include "./ray_tracing.hpp"
#include "./shared.h"
#include "./upscaling.hpp"
#include "./vfx_draws.hpp"

const std::string build_date = __DATE__;
const std::string build_time = __TIME__;

namespace {

ShaderInjectData shader_injection = {.gamma_correction = 1.f};
// The page (its row): 0 HDR & Effects, 1 Graphics.
float current_page = 0.f;

// Graphics (twattila/graphics_page.hpp): the helper's upscalers and frame generation (upscaling.hpp), the rays
// (ray_tracing.hpp: sun shadows, AO, Global Illumination, Path-Traced Ambient). The game has no GT-VBAO, GT-VBGI, Bend or
// ray-traced reflections yet: those rows bind to values that stay 0 (the page's Bindings say the methods are missing).
twattila::feature_settings::AaSliders aa_sliders;
twattila::rt_scene::Sliders rt_sliders;
twattila::feature_settings::SssSliders no_screen_space_shadows;
float no_gtvbao = 0.f;
// The game's own SSR (its settings object's byte 0x4E, which no setting of the game writes: README "Engine facts").
float game_ssr = 0.f;
// Installed when an effect is on at launch (the scene's shaders are kept from the game's start) and the helper is there.
bool ray_tracing_installed = false;
// DLSS Square Root (Experimental): the scene's square root into presets L and M (OnPresent).
float dlss_square_root = 0.f;

// The page's texts (graphics_page.hpp Texts): the game's FXAA / SMAA, the helper's upscalers at 100% (the tone mapper's
// input), the rays' sun shadows and AO in place of the game's.
constexpr twattila::graphics_page::Texts PAGE_TEXTS = {
    .aa_labels = {"Game's FXAA / SMAA", "", "", "", "", "DLSS", "FSR", "XeSS"},
    .aa_tooltip = "Game's FXAA / SMAA: the game's own anti-aliasing (its graphics menu).\n"
                  "DLSS: NVIDIA's (RTX), as DLAA at full resolution, the best. FSR: AMD's, FSR 4 on Radeon RX 6000 and newer,\n"
                  "else 3.1. XeSS: Intel's, any GPU. Ray tracing needs one of them. Needs renodx-tw-dlaa64.exe and its DLLs in\n"
                  "the game folder.",
    .in_game_aa_note = "In-game Anti-Aliasing (FXAA / SMAA) must be Off for DLSS, FSR, XeSS and Frame Generation.",
    .reset_tooltip = "Everything on this page but Anti-Aliasing and Upscaling back to its default: the game's shadows and SSAO.",
    .no_rays_tooltip = "No ray tracing: the game's shadows and SSAO. The rest of this page at its default.",
    .rays_tooltip = "Ray-traced sun shadows, ambient occlusion and global illumination at my settings. The rest of this page at\n"
                    "its default. Needs an upscaler (Anti-Aliasing above); on NVIDIA also turns DLSS Ray Reconstruction on.\n"
                    "Restart the game after turning ray tracing on.",
    .shadow_tooltip = "Game's Shadow Maps: the original. DXR: ray-traced sun shadows in place of the game's. Best with in-game Shadows\n"
                      "on: caves and water look right only then. Needs an upscaler. Restart the game after turning it on.",
    .ao_tooltip = "Soft shadows in corners and where objects meet the ground.\n"
                  "Game's SSAO: the original. RTAO: from rays through the scene, in place of the game's.\n"
                  "Path-Traced: the sky's light itself from Global Illumination's paths, its shade included.\n"
                  "Best with in-game SSAO on: water and effects use it too.\n"
                  "Needs an upscaler. Restart the game after turning it on.",
    .gi_tooltip_start = "Sunlit ground, walls and characters bounce their light and colour into nearby shadows.\n",
    .gi_tooltip_end = "\nRestart the game after turning it on.",
    .units_range_label = "Characters Ray Tracing Range (Experimental)",
    .units_range_tooltip = "Characters farther than this are left out of the ray tracing (their shadows there are a few pixels).\n"
                           "0 m: all characters.",
};
// The page's anti-aliasing: the game's, DLSS, FSR, XeSS.
constexpr std::array<int, 4> AA_METHODS = {0, 5, 6, 7};

bool IsHdrMode() {
  return HDR == 1.f;
}

bool IsPsychoV35() {
  return shader_injection.rendering_mode == RENDERING_MODE_PSYCHO35;
}

bool IsHdrOutput() {
  return shader_injection.swap_chain_encoding != static_cast<float>(twattila::output_encoding::SDR);
}

bool ShowPeak() {
  return IsHdrMode() && IsHdrOutput();
}

// [OURS OP-359: 90 and .50, together the closest to the game's SDR picture in both HDR modes (test/tw_divinity1's pair check);
// ShortFuse's own defaults are 50 and .50]
constexpr float HUE_CLIP_DEFAULT = 90.f;
constexpr float HIGHLIGHT_SATURATION_DEFAULT = 0.5f;

// VFX Brightness and the lights' strength (vfx_draws.hpp), "Extra (Experimental)" on the page.
struct VfxRow {
  const char* key = "";
  const char* label = "";
  divinity::vfx_rows::Row row = {};
  float min = 0.01f;
  float max = 30.f;
  const char* tooltip = "1 = the game's own. Brighter effects also add bloom, and in some levels the game then darkens\n"
                        "the picture a little.";
};
constexpr std::array<VfxRow, divinity::vfx_rows::ROW_COUNT> VFX_ROWS = {{
    {.key = "vfx_fire", .label = "VFX Brightness: Fire & Torches", .row = divinity::vfx_rows::Row::FIRE, .min = 1.f},
    {.key = "vfx_glow",
     .label = "VFX Brightness: Glow, Sparks & Lightning",
     .row = divinity::vfx_rows::Row::GLOW,
     .tooltip = "1 = the game's own. Also the status icons over characters: they share a shader with the glows.\n"
                "Brighter effects also add bloom, and in some levels the game then darkens the picture a little."},
    {.key = "vfx_spells", .label = "VFX Brightness: Spells & Status Effects", .row = divinity::vfx_rows::Row::SPELLS},
    {.key = "vfx_smoke", .label = "VFX Brightness: Smoke, Dust, Clouds, Fog & Snow", .row = divinity::vfx_rows::Row::SMOKE},
    {.key = "vfx_blood", .label = "VFX Brightness: Blood, Splashes, Oil & Poison", .row = divinity::vfx_rows::Row::BLOOD},
    {.key = "vfx_sky", .label = "VFX Brightness: Sky, Sun Beams & Light Shafts", .row = divinity::vfx_rows::Row::SKY},
    {.key = "marker_brightness",
     .label = "Marker & Target Circle Brightness",
     .row = divinity::vfx_rows::Row::MARKERS,
     .min = 0.f,
     .max = 10.f,
     .tooltip = "Brightness of target circles, range previews and chosen bodies. 1 = the game's own."},
    {.key = "player_light",
     .label = "Player Light Intensity",
     .row = divinity::vfx_rows::Row::PLAYER_LIGHT,
     .min = 0.f,
     .max = 2.f,
     .tooltip = "The light around your party, and the few lamps that cast shadows. 1 = the game's own.\n"
                "Needs in-game Shadows and Light Shadows on: with one of them off, Local Light Intensity moves this light."},
    {.key = "local_light",
     .label = "Local Light Intensity",
     .row = divinity::vfx_rows::Row::LOCAL_LIGHT,
     .min = 0.f,
     .max = 2.f,
     .tooltip = "The light that torches, lamps and spells cast around them. 1 = the game's own.\n"
                "With in-game Shadows or Light Shadows off, also the light around your party."},
}};

// Hides the interface (OnPictureDraw), for screenshots.
float ui_off = 0.f;

// Every look row at its default, in `rendering_mode`. Peak, Paper White, UI and Output are the player's.
void ApplyLook(float rendering_mode, float bloom = 1.f) {
  auto rows = twattila::psycho35::Defaults(HUE_CLIP_DEFAULT);
  std::erase_if(rows, [](const auto& row) { return row.first == "hue_clip"; });
  rows.insert(rows.end(), {
                              {"rendering_mode", rendering_mode},
                              {"gamma_correction", 1.f},
                              {"hue_clip_emulation", HUE_CLIP_DEFAULT},
                              {"highlight_saturation_shift", HIGHLIGHT_SATURATION_DEFAULT},
                              {"bloom", bloom},
                              {"vignette", 1.f},
                              {"depth_of_field", 1.f},
                              {"sun_shadow_softness", 1.f},
                              {"GameScreenSpaceReflections", 0.f},
                              {"ui_off", 0.f},
                          });
  for (const auto& row : VFX_ROWS) rows.emplace_back(row.key, 1.f);
  renodx::utils::settings::UpdateSettings(rows);
}

// The game's own picture (the button; a first start on a display without HDR, through Output Auto).
void ApplySdrPreset() {
  ApplyLook(RENDERING_MODE_SDR);
}

// Reset to default, and the first start with HDR: Output Auto takes it once when Windows HDR comes on after a first start without.
void ApplyDefaultPreset() {
  ApplyLook(RENDERING_MODE_EXTENDED);
}

// The 3D view drew this frame (the tone mapper ran): the frame trace's FrameTrace count.
std::atomic_bool tonemap_drawn = false;

// The picture from the tone mapper to the back buffer, and the light shafts' own way before it, lies in RGBA8 targets, the only
// places that cut it at 1 (no shader on the way does): each of its draws gets RGBA16F targets instead (view cloning, asked for
// by the draw and never by size: the anti-aliasing's edge and weight targets have the picture's size and stay). CURSOR_DRAWS
// draw into other pictures too: theirs only when the picture they read (t0) already is a float one (0x323FDD7E: the camera's
// motion blur, the others the cursor's highlight).
constexpr std::array<uint32_t, 4> CURSOR_DRAWS = {0x9B114FEF, 0x83553BB1, 0x323FDD7E, 0x878A9E36};
// The light shafts' own way: the pass that adds them to the scene (0x39D208D4) does not cut them, so Rendering Mode SDR keeps
// the game's RGBA8 there.
constexpr std::array<uint32_t, 6> LIGHT_SHAFT_DRAWS = {0x68B1856C, 0x3147C000, 0x3D82DEFA, 0x25539638, 0xAD516F39, 0x47E69078};

template <uint32_t HASH>
bool OnPictureDraw(reshade::api::command_list* cmd_list) {
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  if constexpr (std::ranges::find(CURSOR_DRAWS, HASH) != CURSOR_DRAWS.end()) {
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> source;
    context->PSGetShaderResources(0, 1, source.GetAddressOf());
    bool is_float = false;
    renodx::utils::resource::GetResourceViewInfo(
        reshade::api::resource_view{reinterpret_cast<uint64_t>(source.Get())},
        [&is_float](const renodx::utils::resource::ResourceViewInfo& info) { is_float = info.is_clone || info.clone_enabled; });
    if (!is_float) return true;
  }
  static std::atomic_bool drawn = false;
  if (!drawn.load(std::memory_order_relaxed) && !drawn.exchange(true)) {
    renodx::utils::log::i(std::format("[Divinity] First draw of 0x{:08X} (Rendering Mode {}, Output {}).", HASH,
                                      shader_injection.rendering_mode, shader_injection.swap_chain_encoding));
  }
  const auto targets = renodx::utils::swapchain::GetRenderTargets(cmd_list);
  bool changed = false;
  if constexpr (std::ranges::find(LIGHT_SHAFT_DRAWS, HASH) != LIGHT_SHAFT_DRAWS.end()) {
    if (!IsHdrMode()) {
      for (const auto& target : targets) {
        if (target.handle == 0u) continue;
        changed = renodx::mods::swapchain::DeactivateCloneHotSwap(cmd_list->get_device(), target) || changed;
      }
      if (changed) {
        renodx::mods::swapchain::FlushDescriptors(cmd_list);
        cmd_list->bind_render_targets_and_depth_stencil(static_cast<uint32_t>(targets.size()), targets.data(),
                                                        renodx::utils::swapchain::GetDepthStencil(cmd_list));
      }
      return true;
    }
  }
  for (const auto& target : targets) {
    changed = renodx::mods::swapchain::ActivateCloneHotSwap(cmd_list->get_device(), target) || changed;
  }
  if (changed) {
    renodx::mods::swapchain::FlushDescriptors(cmd_list);
    renodx::mods::swapchain::RewriteRenderTargets(cmd_list, targets.size(), targets.data(),
                                                  renodx::utils::swapchain::GetDepthStencil(cmd_list));
  }
  // Before the tone mapper its input goes through the helper's upscaler; before CombineUI (the interface over the back buffer)
  // frame generation keeps the image without it (upscaling.hpp).
  if constexpr (HASH == 0x30A1D40D) {
    tonemap_drawn.store(true, std::memory_order_relaxed);
    divinity::upscaling::OnTonemap(context);
  } else if constexpr (HASH == 0x20163A55) {
    divinity::upscaling::OnCombineUi(context);
    return ui_off == 0.f;
  }
  return true;
}

// clang-format off
#define PictureShader(value) {value, {.crc32 = value, .code = __##value, .on_draw = &OnPictureDraw<value>}}
#define PictureDraw(value)   {value, {.crc32 = value, .on_draw = &OnPictureDraw<value>}}

renodx::mods::shader::CustomShaders custom_shaders = {
    PictureDraw(0x68B1856C),    // Light shafts
    PictureDraw(0x3147C000),    // Light shafts
    PictureDraw(0x3D82DEFA),    // Light shafts
    PictureShader(0x25539638),  // Light shafts' SMAA, edges
    PictureDraw(0xAD516F39),    // Light shafts' SMAA, weights
    PictureDraw(0x47E69078),    // Light shafts' SMAA, blend
    PictureShader(0x30A1D40D),  // Tone mapper
    PictureDraw(0x2400D20A),    // Fog of war
    PictureDraw(0xFB839D33),    // SMAA, blend
    PictureDraw(0x35F39F1D),    // FXAA
    PictureShader(0xDDBCD866),  // Vignette
    PictureDraw(0x9B114FEF),    // Highlighting with the cursor
    PictureDraw(0x83553BB1),    // Highlighting with the cursor
    PictureDraw(0x323FDD7E),    // Camera motion blur
    PictureDraw(0x878A9E36),    // Highlighting with the cursor
    PictureShader(0x20163A55),  // CombineUI, the back buffer
    __ALL_CUSTOM_SHADERS,
};
// clang-format on

renodx::utils::settings::Setting* Button(const std::string& label, const std::string& group, const std::string& tooltip,
                                         const std::function<void()>& on_change) {
  return new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::BUTTON,
      .label = label,
      .group = group,
      .tooltip = tooltip,
      .on_change = on_change,
  };
}

// An effect's strength, 1 the game's.
renodx::utils::settings::Setting* StrengthRow(const std::string& key, float* binding, const std::string& label,
                                              const std::string& tooltip, float max) {
  return new renodx::utils::settings::Setting{
      .key = key,
      .binding = binding,
      .default_value = 1.f,
      .label = label,
      .section = "Extra",
      .tooltip = tooltip,
      .max = max,
      .format = "%.2f",
  };
}

// Settings //////////////////////////////////////////////////////////////////////////////////////////////////////////////////
renodx::utils::settings::Settings settings = {
    // A key of its own: the earlier page row's saved numbers meant other pages.
    new renodx::utils::settings::Setting{
        .key = "SettingsPage",
        .binding = &current_page,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .can_reset = false,
        .label = "Settings Mode",
        .labels = {"HDR & Effects", "Graphics"},
        .is_global = true,
    },
    // GammaCorrection (graphicSettings.lsx, 1 by default) goes to a renderer method as 1 / value (EoCApp.exe 0x1407DF7F8 at
    // the start, 0x140AF3AB1 from the options menu); no shader of the game reads a gamma value (the tone map encodes a
    // fixed 1 / 2.2), and a display gamma ramp needs exclusive fullscreen, which the swap chain mod prevents.
    twattila::graphics_page::Note("Use these in-game settings: Gamma Correction at its default.", "General", 0xFFD23C, nullptr),
    twattila::graphics_page::Note(twattila::graphics_page::FULL_DOWNLOAD_NOTE, "General", twattila::graphics_page::WARNING_TINT,
                                  [] { return !twattila::dlaa_bridge::HelperInstalled(); }),
    new renodx::utils::settings::Setting{
        .key = "peak_white_nits",
        .binding = &shader_injection.peak_white_nits,
        .default_value = 400.f,
        .can_reset = false,
        .label = "Peak",
        .section = "General",
        .tooltip = "Maximum brightness output in nits. Starts at your display's own peak.",
        // Displays report less than 400 too (the generic add-on's least, src/games/generic).
        .min = 48.f,
        .max = 10000.f,
        .on_change_value = &twattila::display_peak::OnChange,
        .is_visible = ShowPeak,
    },
    new renodx::utils::settings::Setting{
        .key = "diffuse_white_nits",
        .binding = &shader_injection.diffuse_white_nits,
        .default_value = 203.f,
        .label = "Paper White",
        .section = "General",
        .tooltip = "Brightness of the scene/game.",
        .min = 1.f,
        .max = 500.f,
        .is_visible = IsHdrOutput,
    },
    new renodx::utils::settings::Setting{
        .key = "graphics_white_nits",
        .binding = &shader_injection.graphics_white_nits,
        .default_value = 203.f,
        .label = "UI",
        .section = "General",
        .tooltip = "Brightness of UI and HUD in nits.",
        .min = 1.f,
        .max = 500.f,
        .is_visible = IsHdrOutput,
    },
    new renodx::utils::settings::Setting{
        .key = "rendering_mode",
        .binding = &shader_injection.rendering_mode,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = RENDERING_MODE_EXTENDED,
        .label = "Rendering Mode",
        .section = "General",
        .tooltip = "SDR: the game's own picture.\n"
                   "HDR (Extended): the game's own look, carried on above white (default).\n"
                   "HDR (PsychoV35): Musa's PsychoV35, smoother highlights and more settings (Recommended).",
        .labels = {"SDR", "HDR (Extended)", "HDR (PsychoV35)"},
    },
    new renodx::utils::settings::Setting{
        .key = "gamma_correction",
        .binding = &shader_injection.gamma_correction,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Gamma Correction",
        .section = "General",
        .tooltip = "On: the picture as a gamma 2.2 display shows it, which the game is made for.\n"
                   "Off: gamma 2.0, brighter shadows.",
        .labels = {"Off (Gamma 2.0)", "On (Gamma 2.2)"},
    },
    Button("Reset to default", "preset-line-1", "HDR (Extended), every image setting at its default.\nPeak, Paper White, UI and Output are kept.",
           &ApplyDefaultPreset),
    Button("Recommended", "preset-line-1",
           "HDR (PsychoV35), Bloom at 0.25, every other image setting at its default.\n"
           "Peak, Paper White, UI and Output are kept.",
           [] { ApplyLook(RENDERING_MODE_PSYCHO35, 0.25f); }),
    Button("SDR (monitors without HDR)", "preset-line-1",
           "The game's own picture. Output Auto already gives a monitor without HDR an SDR picture.\nPeak, Paper White, UI and Output are kept.",
           &ApplySdrPreset),
    twattila::graphics_page::Note("Fire too yellow? Lower Hue Clip Emulation. Fire too pale? Lower Highlight Saturation Shift.",
                                  "Bright Colors", 0xFFD23C, IsHdrMode),
    new renodx::utils::settings::Setting{
        .key = "hue_clip_emulation",
        .binding = &shader_injection.hue_clip,
        .default_value = HUE_CLIP_DEFAULT,
        .label = "Hue Clip Emulation",
        .section = "Bright Colors",
        .tooltip = std::format("Bright colors take the hue SDR clips them to: fire more orange / yellow, sky more cyan.\n"
                               "0 = off. Default {:.0f}: the closest to the SDR picture.",
                               HUE_CLIP_DEFAULT),
        .max = 100.f,
        .parse = [](float value) { return value * 0.01f; },
        .is_visible = IsHdrMode,
    },
    new renodx::utils::settings::Setting{
        .key = "highlight_saturation_shift",
        .binding = &shader_injection.highlight_saturation_shift,
        .default_value = HIGHLIGHT_SATURATION_DEFAULT,
        .label = "Highlight Saturation Shift",
        .section = "Bright Colors",
        .tooltip = "Gives bright colors the saturation of the game's SDR look.\n0 = off, 1 = SDR's.",
        .max = 1.f,
        .format = "%.2f",
        .is_visible = IsHdrMode,
    },
    StrengthRow("bloom", &shader_injection.bloom, "Bloom", "Strength of the bloom. 1.00: the game's.", 2.f),
    StrengthRow("vignette", &shader_injection.vignette, "Vignette",
                "Strength of the darkened screen edges, in the levels that have them. 1.00: the game's.", 2.f),
    StrengthRow("depth_of_field", &shader_injection.depth_of_field, "Depth of Field",
                "Strength of the blur outside the focus, in the scenes that have it. 1.00: the game's.", 1.f),
    new renodx::utils::settings::Setting{
        .key = "ui_off",
        .binding = &ui_off,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "UI Off (Screenshots)",
        .section = "Extra",
        .tooltip = "On: the game without its interface. Every start of the game begins with it Off.",
        .labels = {"Off", "On"},
    },
    new renodx::utils::settings::Setting{
        .key = "sun_shadow_softness",
        .binding = &shader_injection.sun_shadow_softness,
        .default_value = 1.f,
        .label = "Sun Shadow Softness (Experimental)",
        .section = "Game's Graphics",
        .tooltip = "How soft the sun's shadows get away from what casts them (Ultra shadows). 1: the game's.",
        .min = 0.25f,
        .max = 3.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "GameScreenSpaceReflections",
        .binding = &game_ssr,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Game's Screen-Space Reflections (Experimental)",
        .section = "Game's Graphics",
        .tooltip = "The game's own screen-space reflections, which its menu does not offer. Restart the game after\n"
                   "changing it.",
        .labels = {"Off", "On"},
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Trace One Frame",
        .section = "Tools",
        .group = "tools",
        .tooltip = "Writes tw_frame_trace.txt next to the game's exe about a second later, for bug reports.",
        .on_change = []() {
          // FrameTrace's on-demand marker (frame_trace.hpp looks for it every 60 presents).
          std::wstring exe(32768, L'\0');
          exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
          std::ofstream(std::filesystem::path(exe).parent_path() / L"renodx_trace_now", std::ios::binary | std::ios::trunc);
          renodx::utils::log::i("[Divinity] Trace One Frame: renodx_trace_now written.");
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Time Each Pass (One Frame)",
        .section = "Tools",
        .group = "tools",
        .tooltip = "The GPU's time of every pass of the next frame into divinity_pass_timing.txt next to the game's exe.",
        .on_change = []() { twattila::pass_timing::Request(); },
    },
};

bool configured = false;
bool attached = false;
bool addon_registered = false;

// The Anti-Aliasing section's status line (graphics_page.hpp Bindings::upscaler_status): the upscaler's, the rays'.
std::string UpscalerStatus() {
  std::string status = divinity::upscaling::Status();
  if (ray_tracing_installed) status += "\n" + twattila::rt_scene::Status();
  return status;
}

// The frame trace's (renodx_trace_now next to the exe; FrameTrace=1 in ReShade.ini's [renodx]: 600 frames of the 3D view
// in). The Graphics page's rows for the next frame: the bridge's use, the upscaler's jitter, the rays, frame generation
// and Reflex.
void OnPresent(reshade::api::command_queue* queue, reshade::api::swapchain* swapchain, const reshade::api::rect*,
               const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  twattila::frame_trace::OnPresent(false, tonemap_drawn.exchange(false, std::memory_order_relaxed));
  auto* device = swapchain->get_device();
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  // DLSS needs NVIDIA's GPU: elsewhere XeSS on Intel's, else FSR (a GPU not known yet changes no saved choice).
  twattila::dlaa_bridge::ReadGpuVendor(reinterpret_cast<ID3D11Device*>(device->get_native()));
  if (aa_sliders.method == 5.f && twattila::dlaa_bridge::gpu_vendor != 0 && !twattila::dlaa_bridge::OnNvidia()) {
    renodx::utils::settings::UpdateSettings({{"AntiAliasing", (twattila::dlaa_bridge::gpu_vendor == 0x8086 ? 7.f : 6.f)}});
  }
  divinity::vfx_draws::Update(IsHdrMode());
  const auto aa = twattila::feature_settings::AaSettings(aa_sliders);
  const bool upscaling = twattila::feature_settings::Upscaling(aa_sliders) && twattila::dlaa_bridge::HelperInstalled();
  auto rays = twattila::rt_scene::SettingsOf(rt_sliders, aa_sliders, divinity::ray_tracing::light_bounce_strength);
  // Path-Traced Ambient for a host without rt_core's ambient cube (Divinity 2's route): the sun pass's sky in the paths
  // (ray_tracing.hpp), the rays' AO off under it (one AO method).
  rays.path_ambient = rt_sliders.path_ambient != 0.f && rays.path_tracing;
  rays.ambient_occlusion = rays.ambient_occlusion && !rays.path_ambient;
  const bool traced = ray_tracing_installed && upscaling && (rays.sun_shadows || rays.ambient_occlusion || rays.light_bounce);
  // Ray Reconstruction with a ray-traced effect only (DLSS's).
  const bool ray_reconstruction = traced && aa.ray_reconstruction;
  const auto display = device->get_resource_desc(swapchain->get_current_back_buffer()).texture;
  talesofarise::upscaling::SetUse({
      .ray_tracing = ray_tracing_installed && upscaling,
      // The G-buffer guides for Ray Reconstruction and the paths (their surfaces' colours).
      .guides = ray_reconstruction || (traced && rays.path_tracing),
      .upscaler = upscaling ? twattila::anti_aliasing::UpscalerOf(aa.method) + 1 : 0u,
      .ray_reconstruction = ray_reconstruction ? aa.ray_reconstruction_preset + 1 : 0u,
      .reflection_distance_hint = aa.reflection_distance_hint,
      .frame_format = twattila::frame_generation::Format(),
      .frame_backend = aa.frame_backend,
      .width = display.width,
      .height = display.height,
  });
  const float texture_steps = twattila::texture_lod_bias::SharperSteps(aa.texture_lod_bias, aa.method == twattila::anti_aliasing::Method::XESS);
  // Before the tone mapper every upscaler takes the light as it is [NV: DLSS Programming Guide 310.9.16 3.1.2]. DLSS Square
  // Root, off [OURS: this game's tone mapper takes no black point off, so its deepest blacks reach DLSS as they are; there
  // the root was up to 0.6 Delta E ITP nearer the truth with L and M, and softer (measured 12-22)]: the shared rule's root
  // for L and M, never under Ray Reconstruction.
  const auto color_stage = ((dlss_square_root != 0.f && !ray_reconstruction) ? twattila::upscaler_feed::ColorStage::TONE_MAPPED
                                                                             : twattila::upscaler_feed::ColorStage::SCENE_LINEAR);
  divinity::upscaling::Update(queue,
                              {.upscaling = upscaling,
                               .preset = aa.dlaa_preset,
                               .square_root = twattila::upscaler_feed::SquareRootFeed(
                                   color_stage, twattila::upscaler_feed::NamedPreset(aa.dlaa_preset, 1.f), ray_reconstruction,
                                   aa.method == twattila::anti_aliasing::Method::DLAA, true),
                               .ray_reconstruction = ray_reconstruction,
                               .ray_reconstruction_preset = aa.ray_reconstruction_preset,
                               .debug_view = aa_sliders.debug_view != 0.f,
                               .fsr_sharpness = aa.fsr_sharpness,
                               .texture_lod_bias = (aa.texture_lod_bias != 0 ? -texture_steps : 0.f)},
                              traced);
  // The ray-traced Light Bounce per pixel on the request SetUse gets.
  if (twattila::rt_scene::RayTracedLightBouncePerPixel(ray_reconstruction)) {
    rays.light_bounce_resolution = 0.f;
  }
  if (ray_tracing_installed) divinity::ray_tracing::Update(rays);
  twattila::frame_generation::Update({
      .multiplier = upscaling ? aa.frame_generation : 0u,
      .reflex_boost = aa.reflex == 2,
      .frame_limit = aa.frame_limit,
      .preset = aa.frame_preset,
      .hud_recomposition = aa.hud_recomposition,
      .debug_view = aa.frame_debug_view,
      .sdr_output = shader_injection.swap_chain_encoding == static_cast<float>(twattila::output_encoding::SDR),
  });
  twattila::reflex::Update(swapchain, aa.reflex, aa.frame_limit);
  // The upscaler is off and frame generation's window hidden: the shared textures and the helper's DLSS back, as Attila's
  // (each present until the set is gone: Release waits for a warm-up's end); made again when it comes on.
  if (const auto& bridge = twattila::dlaa_bridge::bridge; !upscaling && bridge.width != 0 && bridge.shared != nullptr && bridge.shared->ready != 0
      && twattila::frame_generation::Format() == DXGI_FORMAT_UNKNOWN) {
    twattila::dlaa_bridge::Release(true);
  }
}

// The game's device is going away: the upscaler's, the rays', frame generation's and Reflex's objects on it with it, the
// bridge's last.
void OnDestroyHelperDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (ray_tracing_installed) divinity::ray_tracing::Release(device);
  twattila::frame_generation::OnDestroyDevice(native);
  twattila::reflex::OnDestroyDevice(native);
  divinity::upscaling::Release(native);
}

void OnInitSwapchain(reshade::api::swapchain* swapchain, bool resize) {
  // The game's SSR before its renderer starts (it reads the byte at its start and at each settings apply): only in the
  // exe the addresses were read from (README "Engine facts": the Steam EoCApp.exe, linked 0x56FD2C80).
  if (game_ssr != 0.f) {
    const auto* image = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    const auto* headers = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
    if (headers->FileHeader.TimeDateStamp == 0x56FD2C80u && headers->OptionalHeader.SizeOfImage > 0x12E3E38u) {
      if (auto* settings_object = *reinterpret_cast<uint8_t* const*>(image + 0x12E3E30); settings_object != nullptr) {
        settings_object[0x4E] = 1;
        renodx::utils::log::i("[Divinity] Game's Screen-Space Reflections: on in the game's graphics settings.");
      }
    }
  }
  // The game makes 2-4 chains a start.
  twattila::display_peak::Follow(renodx::utils::swapchain::GetPeakNits(swapchain));
}

void ConfigureAddon() {
  if (configured) return;

  // Shaders cb
  renodx::mods::shader::expected_constant_buffer_space = 50;
  renodx::mods::shader::expected_constant_buffer_index = 10;

  // Swapchain cb
  renodx::mods::swapchain::expected_constant_buffer_index = 10;
  renodx::mods::swapchain::expected_constant_buffer_space = 50;

  // Swapchain upgrade settings
  renodx::mods::swapchain::use_resource_cloning = true;
  renodx::mods::swapchain::force_borderless = false;
  renodx::mods::swapchain::prevent_full_screen = true;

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
  renodx::mods::swapchain::resource_upgrade_infos.push_back({
      .old_format = reshade::api::format::r8g8b8a8_unorm,
      .new_format = reshade::api::format::r16g16b16a16_float,
      .ignore_size = true,
      .use_resource_view_cloning = true,
      .use_resource_view_hot_swap = true,
      .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::ANY,
      .usage_include = reshade::api::resource_usage::render_target,
  });

  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "SwapChainEncoding",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = static_cast<float>(twattila::output_encoding::AUTO),
        .label = "Output",
        .section = "Output (Restart Required)",
        .tooltip = "Auto: HDR10 with Windows HDR on, else SDR (default).\n"
                   "HDR10: 10-bit. scRGB: 16-bit. SDR: displays without HDR.",
        .labels = {"HDR10", "scRGB", "SDR", "Auto"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    // A player from before the new HDR part has none of its rows saved: Output Auto's memory of the old rows would keep the
    // SDR preset from a display without HDR.
    float saved_mode = 0.f;
    if (!reshade::get_config_value(nullptr, (renodx::utils::settings::global_name + "-preset1").c_str(), "rendering_mode", saved_mode)) {
      // The rows of an earlier version (up to v1.05) that still mean the same: SDR where the player chose it and not Output Auto
      // (its memory says "sdr"), else both lights (0 to 2, 1 = the game's; the old SDR hid them and drew the game's). A saved HDR
      // look is no first start: Output Auto's SDR preset leaves it. The other look rows have no counterpart here.
      const bool sdr_by_auto = renodx::utils::settings::ReadGlobalString(twattila::output_encoding::PRESET_SWITCH_KEY).starts_with("sdr");
      for (const char* suffix : {"-preset1", "-preset2", "-preset3"}) {
        const std::string preset = renodx::utils::settings::global_name + suffix;
        float old_mode = 0.f;
        float new_mode = 0.f;
        const bool saved_look = reshade::get_config_value(nullptr, preset.c_str(), "tonemap_type", old_mode);
        const bool chosen_sdr = !sdr_by_auto && saved_look && old_mode == 0.f;
        if ((chosen_sdr || old_mode != 0.f) && !reshade::get_config_value(nullptr, preset.c_str(), "rendering_mode", new_mode)) {
          reshade::set_config_value(nullptr, preset.c_str(), "rendering_mode", (chosen_sdr ? RENDERING_MODE_SDR : RENDERING_MODE_EXTENDED));
        }
        if (chosen_sdr) continue;
        for (const auto& [old_key, new_key] : {std::pair{"playerLightIntensity", "player_light"}, std::pair{"playerLightRadius", "local_light"}}) {
          float old_value = 0.f;
          float new_value = 0.f;
          if (reshade::get_config_value(nullptr, preset.c_str(), old_key, old_value)
              && !reshade::get_config_value(nullptr, preset.c_str(), new_key, new_value)) {
            reshade::set_config_value(nullptr, preset.c_str(), new_key, old_value);
          }
        }
      }
      renodx::utils::settings::WriteGlobalString(twattila::output_encoding::PRESET_SWITCH_KEY, "");
    }
    // Decided at each new swap chain (device_loss's create_swapchain, before the swap chain mod's), Auto by Windows HDR
    // for the game's display.
    twattila::output_encoding::Configure({
        .shader_encoding = &shader_injection.swap_chain_encoding,
        .setting = static_cast<int>(setting->GetValue()),
        .first_start_without_hdr = &ApplySdrPreset,
        .first_start_key = "rendering_mode",
        .recommended_preset = &ApplyDefaultPreset,
        .log_name = "[Divinity]",
        .peak_key = "peak_white_nits",
    });
    settings.push_back(setting);
  }

  settings.insert(settings.end(), {
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::Methods({.psycho_v30 = false, .bend = true, .smaa = true, .cmaa2 = true, .detours = true}),
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = "UC2 Extended by Musa and Jon, Hue Clip Emulation and Highlight Saturation Shift by ShortFuse.\n"
                   "Divinity: Original Sin Enhanced Edition by ATN.",
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::HELPER,
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = "Build Date: " + build_date + " - " + build_time,
          .section = "About",
      },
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
          .on_change = []() {
            renodx::utils::platform::LaunchURL("https://www.nexusmods.com/divinityoriginalsinenhancededition/mods/80");
          },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "GitHub (Downloads)",
          .section = "About",
          .group = "line_1",
          .tint = 0x6E7681,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://github.com/arshiatn/renodx/releases"); },
      },
  });

  // PsychoV35's own rows; Hue Clip Emulation serves both HDR modes here ("Bright Colors" above), with its note.
  auto v35_rows = twattila::psycho35::Rows(&shader_injection, IsPsychoV35, HUE_CLIP_DEFAULT);
  std::erase_if(v35_rows, [](renodx::utils::settings::Setting* row) {
    if (!row->key.empty() && row->key != "hue_clip") return false;
    delete row;
    return true;
  });
  // 1 is each level's own fit here (tone_mapper.hlsli ToneMapPsychoV35).
  for (auto* row : v35_rows) {
    constexpr std::string_view OWN = "1 = PsychoV35's own.";
    const size_t at = row->tooltip.find(OWN);
    if (at != std::string::npos && row->key.ends_with("contrast")) row->tooltip.replace(at, OWN.size(), "1 = fitted to the game's look.");
  }
  twattila::psycho35::InsertBefore(&settings, "Extra", v35_rows);
  std::vector<renodx::utils::settings::Setting*> vfx_rows;
  for (const auto& row : VFX_ROWS) {
    vfx_rows.push_back(new renodx::utils::settings::Setting{
        .key = row.key,
        .binding = &divinity::vfx_draws::gains[static_cast<size_t>(row.row)],
        .default_value = 1.f,
        .label = row.label,
        .section = "Extra (Experimental)",
        .tooltip = row.tooltip,
        .min = row.min,
        .max = row.max,
        .format = "%.1f",
        .is_visible = (row.row == divinity::vfx_rows::Row::MARKERS ? std::function<bool()>(IsHdrMode) : nullptr),
    });
  }
  twattila::psycho35::InsertBefore(&settings, "Game's Graphics", vfx_rows);

  // Graphics: the helper's upscalers at 100% (the game has no render scale of its own), Ray Reconstruction, frame
  // generation and Reflex; not the shader anti-aliasing (TW's) or object motion (the camera's alone here). Then the rays'
  // rows (ray_tracing.hpp: sun shadows, AO, Global Illumination's strength and methods, Path-Traced Ambient), the rows the
  // methods leave at Attila's RT/PT values, and the page.
  twattila::feature_settings::AppendAa(&settings, &aa_sliders, false, true, true);
  std::erase_if(settings, [](renodx::utils::settings::Setting* setting) {
    constexpr std::array<std::string_view, 5> SHADER_AA_ROWS = {"AntiAliasingQuality", "AntiAliasingExtraSharpness", "AntiAliasingTaaStrength",
                                                                "AntiAliasingSharpening", "AntiAliasingObjectMotion"};
    if (std::ranges::find(SHADER_AA_ROWS, setting->key) == SHADER_AA_ROWS.end()) return false;
    delete setting;
    return true;
  });
  twattila::rt_scene::AppendSettings(&settings, &rt_sliders, &aa_sliders);
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "light_bounce_strength",
      .binding = &divinity::ray_tracing::light_bounce_strength,
      .default_value = 0.f,
      .label = "Strength",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "Lit ground and walls bounce their light and colour into nearby shadows.\n"
                 "1: physically correct; 0: off.",
      .min = 0.f,
      .max = 4.f,
      .format = "%.2f",
  });
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RayTracedSkipShadowPass",
      .binding = &divinity::ray_tracing::skip_shadow_maps,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 0.f,
      .label = "Skip the Game's Shadow Maps (Experimental)",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "With ray-traced shadows: nothing is drawn into the game's sun shadow maps, the rays replace them. Faster.",
      .labels = {"Off", "On"},
      .is_visible = [] { return rt_sliders.sun_shadows != 0.f; },
  });
  // The page has no place for it yet: it follows its last section, shown with the rays' AO.
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RayTracedSkipGameSsao",
      .binding = &divinity::ray_tracing::skip_ssao,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 0.f,
      .label = "Skip the Game's SSAO (Experimental)",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "With ray-traced AO: the game's SSAO isn't drawn, the rays replace it. Faster.",
      .labels = {"Off", "On"},
      .is_visible = [] { return rt_sliders.ambient_occlusion != 0.f; },
  });
  twattila::graphics_page::SetRaysPresetDefaults(&settings);
  for (auto* setting : settings) {
    // The helper's opacity micromaps over the game's cut-out masks: off until a run shows them in this game.
    if (setting->key == "RayTracedLeafMicromaps" || setting->key == "RayTracedGpuMicromaps") setting->default_value = 0.f;
  }
  twattila::graphics_page::Apply(&settings, {.aa = &aa_sliders,
                                             .sss = &no_screen_space_shadows,
                                             .rt = &rt_sliders,
                                             .ssao_mode = &no_gtvbao,
                                             .light_bounce_strength = &divinity::ray_tracing::light_bounce_strength,
                                             .texts = &PAGE_TEXTS,
                                             .aa_methods = AA_METHODS,
                                             .upscaler_status = &UpscalerStatus,
                                             .has_scale_rows = false,
                                             .lod_bias_at_game_scale = true,
                                             .has_foliage_light = false,
                                             .rays_preset_as_attila = true,
                                             .path_ambient_tested = false,
                                             .has_reflections = false,
                                             .has_gtvbao = false,
                                             .has_screen_space_shadows = false,
                                             .has_gtvbgi = false,
                                             .rays_tested = false,
                                             .has_fog_shadows = false,
                                             .every_row = false});
  for (auto* setting : settings) {
    // No draw of this game is marked as grass for the rays, and its picture is always drawn at the display's size.
    if (setting->key == "RayTracedGrassShadowFix") setting->is_visible = [] { return false; };
    if (setting->key == "RayTracingOutputResolution") {
      setting->tooltip = "More rays for every pixel, each from its own spot of it: less noise, finer shadow edges.\n"
                         "The cost grows with the rays. Match Output is 1 ray here.";
    }
  }
  // Under the page's DLSS Preset row (AppendAa's), whose presets it is for; the presets' buttons leave it, as that section.
  const auto preset_row = std::ranges::find(settings, "AntiAliasingDlaaPreset", &renodx::utils::settings::Setting::key);
  settings.insert(std::next(preset_row), new renodx::utils::settings::Setting{
                                             .key = "DlssSquareRoot",
                                             .binding = &dlss_square_root,
                                             .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
                                             .default_value = 0.f,
                                             .label = "DLSS Square Root (Experimental)",
                                             .section = twattila::graphics_page::AA_SECTION,
                                             .tooltip = "Presets L and M without Ray Reconstruction: steadier blacks, a little less fine detail.\n"
                                                        "Off: NVIDIA's way.",
                                             .labels = {"Off", "On"},
                                             .is_visible = [] { return aa_sliders.method == 5.f; },
                                         });
  // Settings Mode's pages: HDR & Effects, and Graphics (the page's sections); About on both.
  const std::vector<std::string> page_sections = twattila::graphics_page::Sections();
  for (auto* setting : settings) {
    if (setting->key == "SettingsPage" || setting->section == "About") continue;
    const bool graphics = std::ranges::find(page_sections, setting->section) != page_sections.end();
    setting->is_visible = [graphics, shown = setting->is_visible] {
      return (graphics ? current_page == 1.f : current_page == 0.f) && (shown == nullptr || shown());
    };
  }

  configured = true;
}

bool AttachAddon() {
  if (attached) return true;
  // Time Each Pass: before every other draw hook (a skipped draw still gets its stamp).
  twattila::pass_timing::Install("divinity");
  ConfigureAddon();
  // Constants once each for the tone mapper, the exposure, the shadow filter, the sun, fog, SSAO, bloom's combine, the
  // point and spot lights, plain and shadowed, and two of the fire and candle particles' shaders (b0-b13: the frame b13, the
  // view b12; the camera fields are Attila's b0 registers, not this game's); blends of fire, candles and the UI combine.
  twattila::frame_trace::Install({
      .value_hashes = {0x30A1D40D, 0x4E112ABA, 0x8F114E47, 0xCCCB7253, 0xEDA7F8A1, 0x385DCF3C, 0x88B0D842, 0xD39E39C8,
                       0x2F56D195, 0x23B84721, 0x7CBAA94E, 0xED93F883, 0x93AEBB93},
      .value_slots = 14,
      .value_floats = 64,
      .on_demand = true,
      .at_100 = true,
      .blend_hashes = {0xED93F883, 0x93AEBB93, 0x20163A55},
  });
  // Before the swap chain mod: a removed device's chain let go, each new chain's output decided. The game makes a
  // new chain for its window 2-4 times a start and at each window-mode change: the last flip chain is let go first.
  twattila::device_loss::release_flip_chains_before_recreate = true;
  twattila::device_loss::Install();
  reshade::register_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);  // peak nits
  reshade::register_event<reshade::addon_event::present>(OnPresent);
  twattila::display_peak::LoadOwner();
  // The earlier HDR part saved these rows at its own fit's values.
  twattila::graphics_page::ClearSavedRows(1, {"v35_exposure", "v35_highlights", "v35_shadows", "v35_contrast", "v35_highlight_contrast",
                                              "v35_shadow_contrast", "v35_flare", "v35_saturation", "v35_dechroma", "v35_roll_off",
                                              "v35_gamut_compression", "v35_highlight_saturation", "bloom", "vignette"});
  renodx::utils::settings::Use(DLL_PROCESS_ATTACH, &settings, nullptr, &twattila::display_peak::OnPresetChanged);
  // A start without the game's menu would look broken.
  renodx::utils::settings::UpdateSetting("ui_off", 0.f);
  // Scripted runs (RENODX_TW_SET / SHOT, renodx_test_hooks.txt next to the exe): nothing without them.
  twattila::test_hooks::Install(&settings, true, "[Divinity]");
  // The rays when an effect is on at launch (restart to turn the first one on) and the helper is there to trace them;
  // their Debug View over the tone mapper's output.
  ray_tracing_installed = twattila::dlaa_bridge::HelperInstalled()
                          && (rt_sliders.sun_shadows != 0.f || rt_sliders.ambient_occlusion != 0.f || rt_sliders.light_bounce != 0.f);
  if (ray_tracing_installed) {
    custom_shaders[0x30A1D40D].on_drawn = [](reshade::api::command_list* cmd_list) { twattila::rt_scene::OnTonemapDrawn(cmd_list); };
  }
  renodx::mods::swapchain::Use(DLL_PROCESS_ATTACH, &shader_injection);
  renodx::mods::shader::Use(DLL_PROCESS_ATTACH, custom_shaders, &shader_injection);
  // The fast draw dispatch with the resource upgrades' gate (the swap chain mod's view cloning registers them).
  twattila::draw_dispatch::Use(DLL_PROCESS_ATTACH);
  // Graphics: the helper's upscalers (the main camera's jitter, the tone mapper's input), the rays, frame
  // generation (the helper presents; HUD-less images through the swap chain shader, its constants at b10) and Reflex for
  // the game's presents.
  divinity::upscaling::Install();
  if (ray_tracing_installed) divinity::ray_tracing::Install();
  divinity::vfx_draws::Install();
  twattila::frame_generation::Install(__swap_chain_proxy_vertex_shader_dx11, __swap_chain_proxy_pixel_shader_dx11, &shader_injection,
                                      sizeof(shader_injection), __fg_hdr10, 10);
  twattila::reflex::Install();
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyHelperDevice);
  twattila::device_loss::InstallLast();
  attached = true;
  return true;
}

void DetachAddon() {
  if (!attached) return;
  twattila::device_loss::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyHelperDevice);
  twattila::reflex::Uninstall();
  twattila::frame_generation::Uninstall();
  if (ray_tracing_installed) divinity::ray_tracing::Uninstall();
  divinity::vfx_draws::Uninstall();
  divinity::upscaling::Uninstall();
  reshade::unregister_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);  // peak nits
  reshade::unregister_event<reshade::addon_event::present>(OnPresent);
  twattila::draw_dispatch::Use(DLL_PROCESS_DETACH);
  renodx::mods::shader::Use(DLL_PROCESS_DETACH, custom_shaders, &shader_injection);
  renodx::mods::swapchain::Use(DLL_PROCESS_DETACH, &shader_injection);
  twattila::test_hooks::Uninstall();
  renodx::utils::settings::Use(DLL_PROCESS_DETACH, &settings, nullptr);
  twattila::frame_trace::Uninstall();
  twattila::pass_timing::Uninstall();
  attached = false;
}

}  // namespace

// DllMain //////////////////////////////////////////////////////////////////////////////////////////////////////////////////

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX";
extern "C" __declspec(dllexport) constexpr const char* DESCRIPTION = "RenoDX - Divinity: Original Sin Enhanced Edition by ATN";

// ReShade's AddonInit / AddonUninit, outside the loader lock: the helper's bridge waits on its threads when it ends.
extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon_module, HMODULE) {
  if (!addon_registered) {
    if (!reshade::register_addon(addon_module)) return false;
    addon_registered = true;
  }
  return AttachAddon();
}

extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon_module, HMODULE) {
  DetachAddon();
  // Last of the helper's users: the bridge ends with it.
  twattila::dlaa_bridge::Shutdown();
  if (addon_registered) {
    reshade::unregister_addon(addon_module);
    addon_registered = false;
  }
}

BOOL APIENTRY DllMain(HMODULE h_module, DWORD fdw_reason, LPVOID lpv_reserved) {
  switch (fdw_reason) {
    case DLL_PROCESS_ATTACH:
      if (!reshade::register_addon(h_module)) return FALSE;
      addon_registered = true;
      break;
    case DLL_PROCESS_DETACH:
      // ReShade calls AddonUninit before an explicit unload. During process termination, avoid calling into ReShade or
      // RenoDX under the loader lock.
      if (lpv_reserved == nullptr && addon_registered) {
        reshade::unregister_addon(h_module);
        addon_registered = false;
      }
      break;
  }

  return TRUE;
}
