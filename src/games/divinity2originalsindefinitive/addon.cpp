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
#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../mods/shader.hpp"
#include "../../mods/swapchain.hpp"
#include "../../utils/log.hpp"
#include "../../utils/platform.hpp"
#include "../../utils/settings.hpp"
#include "../talesofarise_dlss/frame_trace.hpp"
#include "../twattila/credits.hpp"
#include "../twattila/device_loss.hpp"
#include "../twattila/dlaa_bridge.hpp"
#include "../twattila/draw_dispatch.hpp"
#include "../twattila/feature_settings.hpp"
#include "../twattila/frame_generation.hpp"
#include "../twattila/graphics_page.hpp"
#include "../twattila/output_encoding.hpp"
#include "../twattila/pass_timing.hpp"
#include "../twattila/psycho35_settings.hpp"
#include "../twattila/reflex.hpp"
#include "./dlaa.hpp"
#include "./ray_tracing.hpp"
#include "./screen_space.hpp"
#include "./shadow_map.hpp"
#include "./shared.h"

const std::string build_date = __DATE__;
const std::string build_time = __TIME__;

namespace {

ShaderInjectData shader_injection;
float current_settings_mode = 0.f;
float shadow_map_size = 0.f;  // 0: the game's 2048 cascades, 1: 4096 (shadow_map.hpp)

bool IsAdvancedSettings() {
  return current_settings_mode >= 1.f;
}

bool IsAcesFix() {
  return shader_injection.tonemap_type == 1.f;
}

bool IsAcesTweaked() {
  return shader_injection.tonemap_type == 2.f;
}

bool IsPsychoV30() {
  return shader_injection.tonemap_type == 3.f;
}

bool IsPsychoV35() {
  return shader_injection.tonemap_type == 4.f;
}

bool IsModded() {
  return shader_injection.tonemap_type != 0;
}

bool ShowACESSettings() {
  return IsAdvancedSettings() && IsAcesFix();
}

bool ShowACEStweakedSettings() {
  return IsAdvancedSettings() && IsAcesTweaked();
}

bool ShowPsychoSettings() {
  return IsAdvancedSettings() && IsPsychoV30();
}

bool ShowPsychoV35Settings() {
  return IsAdvancedSettings() && IsPsychoV35();
}

// Hue Clip Emulation's default: 80 as the other per-channel ACES games until test/tw_psychov35 part 6's hue report
// and ATN's eye give D2's own.
constexpr float HUE_CLIP_DEFAULT = 80.f;

// PsychoV35's defaults that follow the game's response (shared.h): its darker shadows and stronger colours.
const std::vector<std::pair<std::string, float>> V35_GAME_RESPONSE = {
    {"v35_contrast", DOS2_V35_CONTRAST},
    {"v35_shadows", DOS2_V35_SHADOWS},
    {"v35_saturation", DOS2_V35_SATURATION},
    {"v35_highlight_contrast", DOS2_V35_HIGHLIGHT_CONTRAST},
};

// Every image control at its default and Rendering Mode Vanilla; Peak, Paper White, UI, Settings Mode and Output kept.
void ApplyResetPreset() {
  renodx::utils::settings::UpdateSettings({
      {"tonemap_type", 1.f},
      {"aces_exposure", 1.f},
      {"aces_contrast", 1.f},
      {"aces_highlights", 1.f},
      {"aces_shadows", 1.f},
      {"aces_saturation", 1.f},
      {"aces_highlight_saturation", 1.f},
      {"aces_tweaked_exposure", 1.f},
      {"aces_tweaked_contrast", 1.f},
      {"aces_tweaked_highlights", 1.f},
      {"aces_tweaked_shadows", 1.f},
      {"aces_tweaked_saturation", 1.f},
      {"aces_tweaked_highlight_saturation", 1.f},
      {"exposure", 1.f},
      {"highlights", 1.f},
      {"shadows", 1.f},
      {"contrast", 1.f},
      {"saturation", 1.f},
      {"cone_response_exponent", 1.f},
      {"fire_color_strength", 0.45f},
      {"fire_color_hue", 0.65f},
      {"aces_tweaked_fire_color_strength", 0.25f},
      {"aces_tweaked_fire_color_hue", 0.60f},
      {"vanilla_fire_color_strength", 0.f},
      {"vanilla_fire_color_hue", 0.75f},
      {"bloom", 1.f},
      {"v35_mid_gray", 0.f},
      {"vanilla_per_channel_shoulder", 1.f},
      {"exact_lut_sampling", 0.f},
      {"sun_shadow_softness", 1.f},
      {"auto_exposure_highlight_protection", 0.f},
      {"auto_exposure_highlight_headroom_stops", 4.f},
      {"fog_strength", 1.f},
      {"vignette", 1.f},
  });
  renodx::utils::settings::UpdateSettings(twattila::psycho35::Defaults(HUE_CLIP_DEFAULT));
  renodx::utils::settings::UpdateSettings(V35_GAME_RESPONSE);
}

// Recommended: PsychoV35 with ATN's bloom (its button; Output Auto once Windows HDR comes on).
void ApplyRecommendedPreset() {
  ApplyResetPreset();
  renodx::utils::settings::UpdateSettings({{"tonemap_type", 4.f}, {"bloom", 0.44f}});
}

// SDR (monitors without HDR): Reset and Off, the game's own picture (its button; Output Auto's first start without
// Windows HDR).
void ApplySdrPreset() {
  ApplyResetPreset();
  renodx::utils::settings::UpdateSettings({{"tonemap_type", 0.f}});
}

bool ShowPsychoFireHue() {
  return ShowPsychoSettings() && shader_injection.fire_color_strength > 0.f;
}

bool ShowACESFireHue() {
  return ShowACEStweakedSettings() && shader_injection.aces_tweaked_fire_color_strength > 0.f;
}

bool ShowVanillaFireHue() {
  return ShowACESSettings() && shader_injection.vanilla_fire_color_strength > 0.f;
}

renodx::mods::shader::CustomShaders custom_shaders = {
    __ALL_CUSTOM_SHADERS
};



// Settings //////////////////////////////////////////////////////////////////////////////////////////////////////////////////
renodx::utils::settings::Settings settings = {
    new renodx::utils::settings::Setting{
        .key = "SettingsMode",
        .binding = &current_settings_mode,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .can_reset = false,
        .label = "Settings Mode",
        .labels = {"Simple", "Advanced"},
        .is_global = true,
    },
    // Gamma Correction //////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .value_type = renodx::utils::settings::SettingValueType::BULLET,
    //     .label = "Correct Windows' washed out gamma decode.",
    //     .section = "Gamma Correction",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "gamma_correction",
    //     .binding = &shader_injection.gamma_correction,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 1.f,
    //     .label = "Enable Correction",
    //     .section = "Gamma Correction",
    //     .tooltip = "Emulate Gamma 2.2 EOTF.\n(Attached to Scene Paper White.)",
    // },
    // new renodx::utils::settings::Setting{
    //     .value_type = renodx::utils::settings::SettingValueType::BUTTON,
    //     .label = "(Google Slides) Further Explanation & Test",
    //     .section = "Gamma Correction",
    //     .group = "button-line-1",
    //     .on_change = []() {
    //       renodx::utils::platform::LaunchURL("https://docs.google.com/presentation/d/e/2PACX-1vSXeLHlbm6repcS7fels1-SXYGRmzziRrnuJ8nDO8J5rsWV3dT1-nVyCKp0Tj_stwx-9qlCI-N6rYIT/pub?start=false&loop=false&slide=id.g3e007eafba8_0_0");
    //     },
    // },
    // Peak //////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .key = "peak_test",
    //     .binding = &shader_injection.peak_test,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 0.f,
    //     .label = "Calibration",
    //     .section = "Peak",
    //     .tooltip = "3 rectangles within a large one.\n\n- Left: Not Visible.\n- Middle: Barely Visible.\n- Right: Easily Visible.\n\n(Ofc, you can always set lower to personal pref.)",
    // },
    // The modded modes' LUT ignores the game's Brightness / Contrast / HDR Max Nits / Paper White (frozen shaper domain,
    // shared.h); its Gamma Correction is open past 1 (PPGammaCorrection not drawn at 1, divinity2.tsv).
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::TEXT,
        .label = "The modded modes ignore the game's Brightness, Contrast and HDR sliders.\n"
                 "Keep the game's Gamma Correction at 1.",
        .section = "General",
    },
    new renodx::utils::settings::Setting{
        .key = "peak_white_nits",
        .binding = &shader_injection.peak_white_nits,
        .default_value = 400.f,
        .can_reset = false,
        .label = "Peak",
        .section = "General",
        .min = 400.f,
        .max = 10000.f,
        .is_enabled = IsModded,
        // .format = "%.2f",
        // .parse = [](float value) { return value / 80.f; },
    },
    // new renodx::utils::settings::Setting{
    //     .key = "whiteclip",
    //     .binding = &shader_injection.whiteclip,
    //     .default_value = 1.f,
    //     .label = "Clip",
    //     .section = "Peak",
    //     .tooltip = "Raise to increase clipping in highlights.",
    //     .min = 0.1f,
    //     .max = 2.f,
    //     .format = "%.2f",
    // },
    // Paper White //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "diffuse_white_nits",
        .binding = &shader_injection.diffuse_white_nits,
        .default_value = 203.f,
        .label = "Paper White",
        .section = "General",
        .min = 1.f,
        .max = 500.f,
        .is_enabled = IsModded,
        // .format = "%.2f",
        // .parse = [](float value) { return value / 80.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "graphics_white_nits",
        .binding = &shader_injection.graphics_white_nits,
        .default_value = 203.f,
        .label = "UI",
        .section = "General",
        .min = 1.f,
        .max = 500.f,
        .is_enabled = IsModded,
        // .format = "%.2f",
        // .parse = [](float value) { return value / 80.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "tonemap_type",
        .binding = &shader_injection.tonemap_type,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 1.f,
        .label = "Rendering Mode",
        .section = "General",
        .tooltip = "Off uses the game's HDR. Vanilla follows the native look with adjustable HDR brightness. Vanilla+ modes change the rendering.",
        .labels = {"Off", "Vanilla", "Vanilla+ (Tweaked ACES)", "Vanilla+ (PsychoV30)", "Vanilla+ (PsychoV35)"},
    },

        // Presets //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended",
        .section = "Presets",
        .group = "preset-buttons-0",
        .tooltip = "Recommended look: Vanilla+ (PsychoV35) with the game's darker shadows and stronger colours, Bloom 0.44.\n"
                   "Peak, Paper White, UI, Settings Mode and Output are kept.",
        .on_change = &ApplyRecommendedPreset,
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Reset",
        .section = "Presets",
        .group = "preset-buttons-0",
        .tooltip = "Every image setting at its default (Rendering Mode Vanilla).\n"
                   "Peak, Paper White, UI, Settings Mode and Output are kept.",
        .on_change = []() { ApplyResetPreset(); },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "SDR (monitors without HDR)",
        .section = "Presets",
        .group = "preset-buttons-0",
        .tooltip = "For SDR monitors: Rendering Mode Off (the game's own picture).\n"
                   "Turn HDR off in the game's graphics options too.",
        .tint = 0xFFC107,
        .on_change = &ApplySdrPreset,
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended (PsychoV30)",
        .section = "Presets",
        .group = "preset-buttons-1",
        .tooltip = "Vanilla+ (PsychoV30) with Fire Colour Correction, Bloom 0.44.\n"
                   "Peak, Paper White, UI, Settings Mode and Output are kept.",
        .on_change = []() {
            renodx::utils::settings::UpdateSetting("tonemap_type", 3.f);
            renodx::utils::settings::UpdateSetting("exposure", 1.00f);
            renodx::utils::settings::UpdateSetting("highlights", 1.00f);
            renodx::utils::settings::UpdateSetting("shadows", 1.00f);
            renodx::utils::settings::UpdateSetting("contrast", 1.00f);
            renodx::utils::settings::UpdateSetting("saturation", 1.00f);
            renodx::utils::settings::UpdateSetting("cone_response_exponent", 1.00f);
            renodx::utils::settings::UpdateSetting("fire_color_strength", 0.45f);
            renodx::utils::settings::UpdateSetting("fire_color_hue", 0.65f);
            renodx::utils::settings::UpdateSetting("bloom", 0.44f);
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended (Tweaked ACES)",
        .section = "Presets",
        .group = "preset-buttons-1",
        .tooltip = "Vanilla+ (Tweaked ACES) with a little less contrast, Fire Colour Correction, Bloom 0.44.\n"
                   "Peak, Paper White, UI, Settings Mode and Output are kept.",
        .on_change = []() {
            renodx::utils::settings::UpdateSetting("tonemap_type", 2.f);
            renodx::utils::settings::UpdateSetting("aces_tweaked_exposure", 1.f);
            renodx::utils::settings::UpdateSetting("aces_tweaked_contrast", 0.88f);
            renodx::utils::settings::UpdateSetting("aces_tweaked_highlights", 1.f);
            renodx::utils::settings::UpdateSetting("aces_tweaked_shadows", 1.05f);
            renodx::utils::settings::UpdateSetting("aces_tweaked_saturation", 1.f);
            renodx::utils::settings::UpdateSetting("aces_tweaked_highlight_saturation", 1.f);
            renodx::utils::settings::UpdateSetting("aces_tweaked_fire_color_strength", 0.49f);
            renodx::utils::settings::UpdateSetting("aces_tweaked_fire_color_hue", 0.39f);
            renodx::utils::settings::UpdateSetting("bloom", 0.44f);
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Closer to Native (PsychoV30)",
        .section = "Presets",
        .group = "preset-buttons-2",
        .tooltip = "Vanilla+ (PsychoV30) with contrast and colour closer to the game's, Bloom 0.44.\n"
                   "Peak, Paper White, UI, Settings Mode and Output are kept.",
        .on_change = []() {
            renodx::utils::settings::UpdateSetting("tonemap_type", 3.f);
            renodx::utils::settings::UpdateSetting("exposure", 1.00f);
            renodx::utils::settings::UpdateSetting("highlights", 1.00f);
            renodx::utils::settings::UpdateSetting("shadows", 0.95f);
            renodx::utils::settings::UpdateSetting("contrast", 1.06f);
            renodx::utils::settings::UpdateSetting("saturation", 1.00f);
            renodx::utils::settings::UpdateSetting("cone_response_exponent", 1.11f);
            renodx::utils::settings::UpdateSetting("fire_color_strength", 0.50f);
            renodx::utils::settings::UpdateSetting("fire_color_hue", 0.65f);
            renodx::utils::settings::UpdateSetting("bloom", 0.44f);
        },
    },
    // PsychoV30 //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "exposure",
        .binding = &shader_injection.exposure,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Exposure",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoV30,
        .is_visible = ShowPsychoSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "highlights",
        .binding = &shader_injection.highlights,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Highlights",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoV30,
        .is_visible = ShowPsychoSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "shadows",
        .binding = &shader_injection.shadows,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Shadows",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoV30,
        .is_visible = ShowPsychoSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "contrast",
        .binding = &shader_injection.contrast,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Contrast",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoV30,
        .is_visible = ShowPsychoSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "saturation",
        .binding = &shader_injection.saturation,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Saturation / Purity",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoV30,
        .is_visible = ShowPsychoSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "cone_response_exponent",
        .binding = &shader_injection.cone_response_exponent,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Cone Response Exponent",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoV30,
        .is_visible = ShowPsychoSettings,
    },

    

    // FOR FIXED_ACES //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "aces_exposure",
        .binding = &shader_injection.aces_exposure,
        .default_value = 1.0f,
        .label = "Exposure",
        .section = "Vanilla",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACESSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_highlights",
        .binding = &shader_injection.aces_highlights,
        .default_value = 1.0f,
        .label = "Highlights",
        .section = "Vanilla",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACESSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_shadows",
        .binding = &shader_injection.aces_shadows,
        .default_value = 1.0f,
        .label = "Shadows",
        .section = "Vanilla",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACESSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_contrast",
        .binding = &shader_injection.aces_contrast,
        .default_value = 1.0f,
        .label = "Contrast",
        .section = "Vanilla",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACESSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_saturation",
        .binding = &shader_injection.aces_saturation,
        .default_value = 1.0f,
        .label = "Saturation",
        .section = "Vanilla",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACESSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_highlight_saturation",
        .binding = &shader_injection.aces_highlight_saturation,
        .default_value = 1.0f,
        .label = "Highlight Saturation",
        .section = "Vanilla",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACESSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "vanilla_per_channel_shoulder",
        .binding = &shader_injection.vanilla_per_channel_shoulder,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Per-Channel Highlights",
        .section = "Vanilla",
        .tooltip = "Peak below 1000 nits (at Paper White 203): each colour rolls off on its own, so fire cores turn\n"
                   "orange / white as in SDR. Off = all colours together (fire stays saturated).",
        .is_visible = ShowACESSettings,
    },


    // FOR TWEAKED ACES //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "aces_tweaked_exposure",
        .binding = &shader_injection.aces_tweaked_exposure,
        .default_value = 1.0f,
        .label = "Exposure",
        .section = "Tweaked ACES",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACEStweakedSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_tweaked_highlights",
        .binding = &shader_injection.aces_tweaked_highlights,
        .default_value = 1.0f,
        .label = "Highlights",
        .section = "Tweaked ACES",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACEStweakedSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_tweaked_shadows",
        .binding = &shader_injection.aces_tweaked_shadows,
        .default_value = 1.0f,
        .label = "Shadows",
        .section = "Tweaked ACES",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACEStweakedSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_tweaked_contrast",
        .binding = &shader_injection.aces_tweaked_contrast,
        .default_value = 1.0f,
        .label = "Contrast",
        .section = "Tweaked ACES",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACEStweakedSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_tweaked_saturation",
        .binding = &shader_injection.aces_tweaked_saturation,
        .default_value = 1.0f,
        .label = "Saturation",
        .section = "Tweaked ACES",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACEStweakedSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_tweaked_highlight_saturation",
        .binding = &shader_injection.aces_tweaked_highlight_saturation,
        .default_value = 1.0f,
        .label = "Highlight Saturation",
        .section = "Tweaked ACES",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.2f",
        .is_visible = ShowACEStweakedSettings,
    },



    // Independent fire controls. Existing unprefixed keys belong to Psycho.
    new renodx::utils::settings::Setting{
        .key = "vanilla_fire_color_strength",
        .binding = &shader_injection.vanilla_fire_color_strength,
        .default_value = 0.f,
        .label = "Fire Colour Correction",
        .section = "Highlight Colours (For Native)",
        .tooltip = "Vanilla only. 0 = off, 1 = full correction. Changes bright reddish/orange colours while preserving luminance. Other bright red materials can also be affected.",
        .min = 0.00f,
        .max = 1.00f,
        .format = "%.2f",
        .is_visible = ShowACESSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "vanilla_fire_color_hue",
        .binding = &shader_injection.vanilla_fire_color_hue,
        .default_value = 0.75f,
        .label = "Fire Hue: Red to Yellow",
        .section = "Highlight Colours (For Native)",
        .tooltip = "Target hue: 0 = red, 1 = yellow. White highlights remain white; the selected peak limits the available colour change.",
        .min = 0.00f,
        .max = 1.00f,
        .format = "%.2f",
        .is_visible = ShowVanillaFireHue,
    },
    new renodx::utils::settings::Setting{
        .key = "fire_color_strength",
        .binding = &shader_injection.fire_color_strength,
        .default_value = 0.45f,
        .label = "Fire Colour Correction",
        .section = "Highlight Colours (For PsychoV30)",
        .tooltip = "PsychoV30 only. 0 = off, 1 = full correction. Changes bright reddish/pinkish colours while preserving luminance. Other bright red materials can also be affected.",
        .min = 0.00f,
        .max = 1.00f,
        .format = "%.2f",
        .is_visible = ShowPsychoSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "fire_color_hue",
        .binding = &shader_injection.fire_color_hue,
        .default_value = 0.65f,
        .label = "Fire Hue: Red to Yellow",
        .section = "Highlight Colours (For PsychoV30)",
        .tooltip = "Target hue: 0 = red, 1 = yellow. White highlights remain white; the selected peak limits the available colour change.",
        .min = 0.00f,
        .max = 1.00f,
        .format = "%.2f",
        .is_visible = ShowPsychoFireHue,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_tweaked_fire_color_strength",
        .binding = &shader_injection.aces_tweaked_fire_color_strength,
        .default_value = 0.25f,
        .label = "Fire Colour Correction",
        .section = "Highlight Colours (For Tweaked ACES)",
        .tooltip = "Tweaked ACES only. 0 = off, 1 = full correction. Changes bright reddish/pinkish colours while preserving luminance. Other bright red materials can also be affected.",
        .min = 0.00f,
        .max = 1.00f,
        .format = "%.2f",
        .is_visible = ShowACEStweakedSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "aces_tweaked_fire_color_hue",
        .binding = &shader_injection.aces_tweaked_fire_color_hue,
        .default_value = 0.60f,
        .label = "Fire Hue: Red to Yellow",
        .section = "Highlight Colours (For Tweaked ACES)",
        .tooltip = "Target hue: 0 = red, 1 = yellow. White highlights remain white; the selected peak limits the available colour change.",
        .min = 0.00f,
        .max = 1.00f,
        .format = "%.2f",
        .is_visible = ShowACESFireHue,
    },


    // Extra //////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .key = "dof",
    //     .binding = &shader_injection.dof,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 1.f,
    //     .label = "Depth of Field",
    //     .section = "Extra",
    //     .tooltip = "Toggle depth of field effect.",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "uvdistort",
    //     .binding = &shader_injection.uvdistort,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 1.f,
    //     .label = "Lens Distortion",
    //     .section = "Extra",
    //     .tooltip = "Toggle lens distortion on color.",
    // },
    new renodx::utils::settings::Setting{
        .key = "bloom",
        .binding = &shader_injection.bloom,
        .default_value = 1.f,
        .label = "Bloom",
        .section = "Extra",
        .tooltip = "Bloom multiplier.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
        .is_visible = IsAdvancedSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "exact_lut_sampling",
        .binding = &shader_injection.exact_lut_sampling,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Exact Colour LUT (Experimental)",
        .section = "Extra",
        .tooltip = "The game reads its colour LUT half a step off: mid gray about a fifth darker than the mode sets it.\n"
                   "On: read exactly (Vanilla and Vanilla+ modes; brighter mid tones). Off: the game's own reading.",
        .is_enabled = IsModded,
        .is_visible = IsAdvancedSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "sun_shadow_softness",
        .binding = &shader_injection.sun_shadow_softness,
        .default_value = 1.f,
        .label = "Sun Shadow Softness (Experimental)",
        .section = "Extra",
        .tooltip = "How soft the sun's shadows get away from what casts them. 1: the game's.",
        .min = 0.25f,
        .max = 3.f,
        .format = "%.2f",
        .is_visible = IsAdvancedSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "fog_strength",
        .binding = &shader_injection.fog_strength,
        .default_value = 1.f,
        .label = "Fog (Experimental)",
        .section = "Extra",
        .tooltip = "How thick the distance and height fog is. 1: the game's.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
        .is_visible = IsAdvancedSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "vignette",
        .binding = &shader_injection.vignette,
        .default_value = 1.f,
        .label = "Vignette",
        .section = "Extra",
        .tooltip = "How dark the picture's edges get where the game darkens them. 1: the game's; 0: none.",
        .min = 0.f,
        .max = 1.f,
        .format = "%.2f",
        .is_visible = IsAdvancedSettings,
    },
    // The Total War games' two rows and keys (autoexposure00, PPDownSampleLog2).
    new renodx::utils::settings::Setting{
        .key = "auto_exposure_highlight_protection",
        .binding = &shader_injection.auto_exposure_highlight_protection,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Modded Auto Exposure (Experimental)",
        .section = "Extra",
        .tooltip = "The sun, fires and spells darken the whole picture less when the camera looks at them. Their own "
                   "brightness stays. Off is the game's.",
        .labels = {"Off (Game's)", "On"},
        .is_visible = IsAdvancedSettings,
    },
    new renodx::utils::settings::Setting{
        .key = "auto_exposure_highlight_headroom_stops",
        .binding = &shader_injection.auto_exposure_highlight_headroom_stops,
        .default_value = 4.f,
        .label = "Modded Auto Exposure: Sensitivity",
        .section = "Extra",
        .tooltip = "How much brighter than the picture a highlight may count, in stops. Lower: steadier exposure; higher: "
                   "closer to the game's.",
        .min = 1.f,
        .max = 8.f,
        .format = "%.0f",
        .is_enabled = [] { return shader_injection.auto_exposure_highlight_protection != 0.f; },
        .is_visible = IsAdvancedSettings,
    },
    // new renodx::utils::settings::Setting{
    //     .key = "vignette",
    //     .binding = &shader_injection.vignette,
    //     .default_value = 1.f,
    //     .label = "Vignette",
    //     .section = "Extra",
    //     .tooltip = "Multiplier on vignette mask.",
    //     .min = 0.f,
    //     .max = 1.f,
    //     .format = "%.2f",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "filmgrain",
    //     .binding = &shader_injection.filmgrain,
    //     .default_value = 1.f,
    //     .label = "Film Grain",
    //     .section = "Extra",
    //     .tooltip = "Multiplier on film grain effect.",
    //     .min = 0.f,
    //     .max = 1.f,
    //     .format = "%.2f",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "lut",
    //     .binding = &shader_injection.lut,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 1.f,
    //     .label = "LUT (Debug)",
    //     .section = "Extra",
    //     .tooltip = "Toggle color grading via LUT.",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "ui",
    //     .binding = &shader_injection.ui,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 1.f,
    //     .label = "UI (Debug)",
    //     .section = "Extra",
    //     .tooltip = "Toggle UI elements, enough for screenshot in pause menu.",
    // },

    // FPS Limit //////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .key = "fps_limit",
    //     .binding = &renodx::utils::swapchain::fps_limit,
    //     .default_value = 0.f,
    //     .can_reset = true,
    //     .label = "Value",
    //     .section = "FPS Limit",
    //     .min = 0.f,
    //     .max = 240.f,
    // },
};


bool initialized = false;

constexpr uint32_t LUT_BUILDER_HASH = 0x7016F292;  // t00, PPComputeLUT (HDR and SDR LUTs)
constexpr uint32_t APPLY_LUT_HASH = 0xC5E7DE4B;    // t01, PPApplyLUT: DLAA on its input (dlaa.hpp)
constexpr uint32_t COMBINE_UI_HASH = 0x2EDB0AFA;   // ui00, CombineUI_HDR: its t0 is frame generation's HUD-less picture
constexpr uint32_t SIGHT_HASH = 0xA3A4EC44;        // outlines00, EoCSight_HDR: binds PerView b12
constexpr uint32_t ORTHO_SIGHT_HASH = 0x5C4137E2;  // outlines02, the orthographic camera's EoCSight_HDR
// The game's own bytes (no code), level A in R1 / R1b (EngineShaders.pak names): LinearizeDepth reads the scene's depth at
// t0 (dlaa.hpp keeps it), SMAABlendingWeightCalculation (the scene's; its light volumes' is A2CA49F6) and PPFXAA (level B:
// not in a trace, AntiAliasing 2 in both runs) give way to DLAA.
constexpr uint32_t LINEARIZE_DEPTH_HASH = 0xCB4F88B7;
constexpr uint32_t SMAA_WEIGHTS_HASH = 0x50B25933;
constexpr uint32_t FXAA_HASH = 0x02DC3AD9;
// ClusteredLightingWithSSAO (perspective): PerFrame bound at its b13 (the sun's direction for the rays, ray_tracing.hpp).
constexpr uint32_t CLUSTERED_LIGHTING_HASH = 0xA6E6A660;
// DeferredSSR's march and DeferredSSRCombine (perspective; level B, no trace with the game's SSR on yet): left out under
// the rays' reflections (ray_tracing.hpp).
constexpr uint32_t REFLECTION_MARCH_HASH = 0xEB5998CF;
constexpr uint32_t REFLECTION_COMBINE_HASH = 0x0FA22D5A;

// The graphics page's anti-aliasing: the game's, the helper's DLSS, FSR and XeSS (dlaa.hpp: in DLSS's place).
constexpr std::array<int, 4> AA_METHODS = {0, 5, 6, 7};
constexpr twattila::graphics_page::Texts PAGE_TEXTS = {
    .aa_labels = {"Game's", "", "", "", "", "DLSS", "FSR (Experimental)", "XeSS (Experimental)"},
    .aa_tooltip =
        "Game's: the game's own (SMAA, FXAA or off).\n"
        "DLSS: NVIDIA's DLAA (RTX), in place of the game's SMAA or FXAA. FSR: AMD's, FSR 4 on Radeon RX 6000 and\n"
        "newer, else 3.1. XeSS: Intel's, any GPU. Both in DLSS's place. Ray tracing needs one of them.\n"
        "Needs renodx-tw-dlaa64.exe and its DLLs in the game folder.",
    .in_game_aa_note = "DLSS, FSR and XeSS take the place of the game's SMAA or FXAA: any in-game Anti-Aliasing works.",
    .reset_tooltip = "Everything on this page but Anti-Aliasing back to its default: the game's shadows and AO.",
    .no_rays_tooltip = "The game's own shadows and ambient occlusion. The rest of this page at its default.",
    .rays_tooltip = "Ray-traced sun shadows, ambient occlusion, global illumination and reflections at my settings. The rest of\n"
                    "this page at its default.\n"
                    "Needs an upscaler (Anti-Aliasing above). Restart the game after turning ray tracing on.",
    .shadow_tooltip = "Game's Shadow Maps: the original. Bend Screen-Space (Experimental): fine contact shadows from what is on\n"
                      "screen over the game's maps. DXR: ray-traced sun shadows in their place (keep in-game shadows on).\n"
                      "Needs an upscaler. Restart the game after turning it on.",
    .ao_tooltip = "Soft shadows in corners and where objects meet the ground. Keep in-game SSAO on.\n"
                  "Game's SSAO: the original. GT-VBAO (Experimental): in its place, objects have a thickness, so light\n"
                  "gets behind thin ones. RTAO: from rays through the scene, in its place.\n"
                  "Path-Traced: the sky's light itself from Global Illumination's paths, its shade included.\n"
                  "The last two need an upscaler. Restart the game after turning them on.",
    .gi_tooltip_start = "Sunlit ground, walls and characters bounce their light and colour into nearby shadows.\n",
    .gi_tooltip_end = "\nGT-VBGI is Experimental here. Restart the game after turning the rays' or the paths' on.",
    .reflections_tooltip = "Reflections on metal, water and polished floors.\n"
                           "Game's SSR: the original (its light probes, with in-game SSR its screen-space reflections). DXR: from\n"
                           "rays, also what is off screen or hidden, in their place. Needs an upscaler. Restart the game after turning it on.",
};

// Each replaced shader's first use is logged once (the "applied" lines of a data run); a bit per custom shader.
std::atomic_uint64_t applied_shaders = 0;

// The traced frame (frame_trace: renodx_trace_now next to the exe, RENODX_TW_SET's "trace" or the Advanced button) also
// gets a constant buffer's registers, read through a staging copy (that frame only).
void AppendConstants(reshade::api::command_list* cmd_list, bool compute, UINT slot, UINT registers, const std::string& label) {
  auto* context = talesofarise::frame_trace::internal::NativeContext(cmd_list);
  if (context == nullptr) return;
  Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
  if (compute) {
    context->CSGetConstantBuffers(slot, 1, &buffer);
  } else {
    context->PSGetConstantBuffers(slot, 1, &buffer);
  }
  if (buffer == nullptr) {
    talesofarise::frame_trace::internal::Append(label + ": not bound");
    return;
  }
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  desc.StructureByteStride = 0;
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  context->GetDevice(&device);
  Microsoft::WRL::ComPtr<ID3D11Buffer> staging;
  if (FAILED(device->CreateBuffer(&desc, nullptr, &staging))) return;
  context->CopyResource(staging.Get(), buffer.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return;
  const auto* values = static_cast<const float*>(mapped.pData);
  std::string line = label + ":";
  for (UINT c = 0; c < std::min(registers, desc.ByteWidth / 16u); ++c) {
    line += std::format(" c{}=({:.9g} {:.9g} {:.9g} {:.9g})", c, values[c * 4], values[c * 4 + 1], values[c * 4 + 2], values[c * 4 + 3]);
  }
  context->Unmap(staging.Get(), 0);
  talesofarise::frame_trace::internal::Append(line);
}

// The frame trace's frame (Time Each Pass has its own present event); the helper's rows for the next frame.
void OnPresent(reshade::api::command_queue*, reshade::api::swapchain* swapchain, const reshade::api::rect*, const reshade::api::rect*,
               uint32_t, const reshade::api::rect*) {
  talesofarise::frame_trace::OnPresent("divinity2");
  // Before any setting is read this frame: DLSS never starts on another vendor's GPU, a saved DLSS or a preset's is XeSS
  // on Intel's, else FSR (Attila's).
  twattila::dlaa_bridge::ReadGpuVendor(reinterpret_cast<ID3D11Device*>(swapchain->get_device()->get_native()));
  if (divinity2::dlaa::sliders.method == 5.f && !twattila::dlaa_bridge::OnNvidia()) {
    renodx::utils::settings::UpdateSettings({{"AntiAliasing", (twattila::dlaa_bridge::gpu_vendor == 0x8086 ? 7.f : 6.f)}});
  }
  // Frame generation (DLAA keeps the frames: dlaa.hpp) and Reflex from the page's rows, as Attila's.
  const twattila::anti_aliasing::Settings aa = twattila::feature_settings::AaSettings(divinity2::dlaa::sliders);
  twattila::frame_generation::Update({
      .multiplier = (divinity2::dlaa::sliders.method != 0.f ? aa.frame_generation : 0u),
      .reflex_boost = (aa.reflex == 2u),
      .frame_limit = aa.frame_limit,
      .preset = aa.frame_preset,
      .hud_recomposition = aa.hud_recomposition,
      .debug_view = aa.frame_debug_view,
  });
  twattila::reflex::Update(swapchain, aa.reflex, aa.frame_limit);
}

}  // namespace

namespace divinity2::test_hooks {
// RENODX_TW_PROFILE has nothing to record here (no ray-tracing scene).
inline void StartProfile() {
  renodx::utils::log::w("[Divinity 2] Test: RENODX_TW_PROFILE: no profile in this add-on.");
}
}  // namespace divinity2::test_hooks

#define RENODX_TEST_HOOKS_PROFILE divinity2::test_hooks::StartProfile
#include "../twattila/test_hooks.hpp"

// DllMain //////////////////////////////////////////////////////////////////////////////////////////////////////////////////

void OnInitSwapchain(reshade::api::swapchain* swapchain, bool resize) {
  auto peak = renodx::utils::swapchain::GetPeakNits(swapchain);
  auto white_level = 203.f;
  if (!peak.has_value()) {
    peak = 1000.f;
  }

  // find and set
  for (auto& setting : settings) {
    if (setting->binding != &shader_injection.peak_white_nits) continue;
    setting->default_value = peak.value();
    setting->max = std::max(peak.value(), setting->max);
    setting->can_reset = true;
    break;
  }

  // settings[3]->default_value = renodx::utils::swapchain::ComputeReferenceWhite(peak.value());
}

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX";
extern "C" __declspec(dllexport) constexpr const char* DESCRIPTION = "RenoDX for Divinity: Original Sin 2 Definitive Edition by ATN";

// Settings, shader data and the swap chain mod's options, before any ReShade event (the page dump driver calls it too).
void ConfigureAddon() {
  // Shaders cb
  renodx::mods::shader::expected_constant_buffer_space = 50;
  renodx::mods::shader::expected_constant_buffer_index = 10;

  // Swapchain cb
  renodx::mods::swapchain::expected_constant_buffer_index = 10;
  renodx::mods::swapchain::expected_constant_buffer_space = 50;

  // Swapchain upgrade settings
  renodx::mods::swapchain::use_resource_cloning = false;
  renodx::mods::swapchain::force_borderless = false;
  renodx::mods::swapchain::prevent_full_screen = false;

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

  // // Resource Upgrades
  // #if RENODX_MODS_SWAPCHAIN_VERSION == 2
  //     renodx::mods::swapchain::resource_upgrade_infos.push_back({
  // #else
  //     renodx::mods::swapchain::swap_chain_upgrade_targets.push_back({
  // #endif
  //     .old_format = reshade::api::format::r10g10b10a2_unorm,
  //     .new_format = reshade::api::format::r16g16b16a16_float,
  //     .ignore_size = true,
  //     .use_resource_view_cloning = true, //TODO: needed?
  //     .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER,
  //     .usage_include = reshade::api::resource_usage::render_target,
  // });

  // Output (twattila/output_encoding.hpp): the game makes its own HDR10 chain (game_owned_output: the chain and the proxy
  // stay HDR10), decided at each new swap chain (device_loss's create_swapchain): Auto gives a first start without
  // Windows HDR the SDR preset, the Recommended one when Windows HDR comes on, as the other games. The row's values are
  // HDR10 (0, as saved before) and Auto.
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "SwapChainEncoding",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 1.f,
        .label = "Output",
        .section = "Output (Restart Required)",
        .tooltip = "The game makes its own HDR10 output (HDR on or off in its graphics options).\n"
                   "Auto (default): a first start without Windows HDR gets the SDR preset, Recommended once Windows HDR is on.\n"
                   "HDR10: the presets stay as you set them.",
        .labels = {"HDR10", "Auto"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    renodx::mods::swapchain::SetUseHDR10(true);
    twattila::output_encoding::Configure({
        .shader_encoding = &shader_injection.swap_chain_encoding,
        .setting = (setting->GetValue() == 0.f ? twattila::output_encoding::HDR10 : twattila::output_encoding::AUTO),
        .hdr_encoding = [](int) { return twattila::output_encoding::HDR10; },
        .first_start_without_hdr = &ApplySdrPreset,
        .first_start_key = "tonemap_type",
        .recommended_preset = &ApplyRecommendedPreset,
        .log_name = "[Divinity 2]",
        .game_owned_output = true,
    });
    settings.push_back(setting);
  }

  // Experimental, off (D2-8b): the game keeps its scene (lighting, forward passes, bloom, PPApplyLUT's input) in
  // R11G11B10_FLOAT, 6 / 6 / 5 mantissa bits. On, its back-buffer-shaped R11G11B10F render targets are created as RGBA16F
  // with cloned views (read at the next start). Cloned views need resource cloning, which also routes the back buffer
  // through the swap chain proxy. Alpha: those targets had none; a pass that reads it gets the written alpha instead of
  // 1 (both to check in game).
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "HigherPrecisionScene",
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Higher Precision Scene (Experimental)",
        .section = "Output (Restart Required)",
        .tooltip = "16-bit scene colour instead of the game's 11-bit: smoother skies and highlights. Restart the game.",
        .is_global = true,
        .is_visible = IsAdvancedSettings,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    if (setting->GetValue() != 0.f) {
      renodx::mods::swapchain::use_resource_cloning = true;
      renodx::mods::swapchain::resource_upgrade_infos.push_back({
          .old_format = reshade::api::format::r11g11b10_float,
          .new_format = reshade::api::format::r16g16b16a16_float,
          .use_resource_view_cloning = true,
          .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER,
          .usage_include = reshade::api::resource_usage::render_target | reshade::api::resource_usage::copy_dest,
      });
    }
    settings.push_back(setting);
  }

  settings.insert(settings.end(), {
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "Trace One Frame",
          .section = "Debug",
          .tooltip = "Writes the next frame's draws, their formats and the colour LUT's settings to\n"
                     "divinity2_frame_trace.txt next to the game's exe.",
          .on_change = []() { talesofarise::frame_trace::Request(); },
          .is_visible = IsAdvancedSettings,
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "Time Each Pass (One Frame)",
          .section = "Debug",
          .tooltip = "The GPU's time of every pass of the next frame into divinity2_pass_timing.txt next to the game's exe.",
          .on_change = []() { twattila::pass_timing::Request(); },
          .is_visible = IsAdvancedSettings,
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::RENODX_PSYCHO_V30_V35,
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::ACES,
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = "Build Date: " + build_date + " - " + build_time,
          .section = "About",
          .is_visible = IsAdvancedSettings,
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "ATN's Ko-fi",
          .section = "About",
          .group = "about-buttons",
          .tint = 0xFF5A16,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://ko-fi.com/atnthegreat"); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "NexusMods",
          .section = "About",
          .group = "about-buttons",
          .tint = 0x2196F3,
          .on_change = []() {
            renodx::utils::platform::LaunchURL("https://www.nexusmods.com/divinityoriginalsin2definitiveedition/mods/547");
          },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "GitHub (Downloads)",
          .section = "About",
          .group = "about-buttons",
          .tint = 0x6E7681,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://github.com/arshiatn/renodx/releases"); },
      },
  });

  auto v35_rows = twattila::psycho35::Rows(&shader_injection, ShowPsychoV35Settings, HUE_CLIP_DEFAULT);
  for (auto* row : v35_rows) {
    for (const auto& [key, value] : V35_GAME_RESPONSE) {
      if (row->key == key) {
        row->default_value = value;
      }
    }
  }
  twattila::psycho35::InsertBefore(&settings, "Psycho V30", v35_rows);
  twattila::psycho35::InsertBefore(
      &settings, "Psycho V30",
      {new renodx::utils::settings::Setting{
          .key = "v35_mid_gray",
          .binding = &shader_injection.v35_mid_gray,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Mid Gray",
          .section = "PsychoV35",
          .tooltip = "How bright mid gray is: as in the game's HDR (default) or as in its SDR picture (a little brighter).",
          .labels = {"Game's HDR", "Game's SDR"},
          .is_enabled = ShowPsychoV35Settings,
          .is_visible = ShowPsychoV35Settings,
      }});

  // Each replaced shader's first use goes to the log; on a traced frame the LUT builder's constants (both LUTs)
  // and the view's (at the sight pass) go to the trace.
  uint32_t shader_index = 0;
  for (auto& [hash, shader] : custom_shaders) {
    const uint64_t bit = uint64_t{1} << shader_index++;
    shader.on_draw = [hash, bit](reshade::api::command_list* cmd_list) {
      if ((applied_shaders.load(std::memory_order_relaxed) & bit) == 0 && (applied_shaders.fetch_or(bit) & bit) == 0) {
        renodx::utils::log::i(std::format("[Divinity 2] Replaced shader 0x{:08X} applied (Rendering Mode {:.0f}).", hash,
                                          shader_injection.tonemap_type));
      }
      if (hash == APPLY_LUT_HASH) {
        divinity2::dlaa::OnApplyLut(cmd_list);
      } else if (hash == COMBINE_UI_HASH) {
        divinity2::dlaa::KeepPicture(cmd_list);
      } else if (std::ranges::find(divinity2::ray_tracing::internal::SUN_MASK_SHADERS, hash)
                     != divinity2::ray_tracing::internal::SUN_MASK_SHADERS.end()
                 && divinity2::ray_tracing::ReplaceSunMask(cmd_list)) {
        return false;
      }
      if (!talesofarise::frame_trace::internal::state.tracing.load(std::memory_order_relaxed)) return true;
      switch (hash) {
        case LUT_BUILDER_HASH:
          AppendConstants(cmd_list, true, 0, 33,
                          "PPComputeLUT cb0 (c0 luminance apply / red / highlights fix, c1-20 grading, c21 ranges, c22-25 "
                          "white balance, c26-32 Params: TsParams, c31.zw / c32.x shaper, c32.y HDR gamma, c32.z output "
                          "device bits: 1.4e-45 = HDR)");
          break;
        case SIGHT_HASH:
        case ORTHO_SIGHT_HASH:
          AppendConstants(cmd_list, false, 12, 15,
                          std::string("PerView b12 at ") +
                              (hash == SIGHT_HASH ? "EoCSight_HDR" : "the orthographic EoCSight_HDR") +
                              " (c0-3 View, c4-7 Projection, c8-11 ViewProjection, c12 ViewPos, c13 ViewInfo: far, "
                              "near, width, height, c14 ScaleAndBias)");
          break;
        default:
          break;
      }
      return true;
    };
  }
  // After DLAA its input goes back; the rays' Debug View over its output.
  custom_shaders[APPLY_LUT_HASH].on_drawn = [](reshade::api::command_list* cmd_list) {
    divinity2::dlaa::OnApplyLutDrawn(cmd_list);
    if (divinity2::dlaa::rays) twattila::rt_scene::OnTonemapDrawn(cmd_list);
  };
  custom_shaders[LINEARIZE_DEPTH_HASH] = {
      .crc32 = LINEARIZE_DEPTH_HASH,
      .on_draw = [](reshade::api::command_list* cmd_list) {
        divinity2::dlaa::KeepDepth(cmd_list);
        return true;
      },
      .on_drawn = divinity2::ray_tracing::Trace,
  };
  // After it the light bounce: the rays' or the paths', or GT-VBGI (one method: Global Illumination's).
  custom_shaders[CLUSTERED_LIGHTING_HASH] = {
      .crc32 = CLUSTERED_LIGHTING_HASH,
      .on_draw = [](reshade::api::command_list* cmd_list) {
        divinity2::ray_tracing::OnLighting(cmd_list);
        return true;
      },
      .on_drawn = [](reshade::api::command_list* cmd_list) {
        divinity2::ray_tracing::LightBounce(cmd_list);
        divinity2::screen_space::OnLit(cmd_list);
      },
  };
  custom_shaders[REFLECTION_MARCH_HASH] = {
      .crc32 = REFLECTION_MARCH_HASH,
      .on_draw = [](reshade::api::command_list* cmd_list) { return !divinity2::ray_tracing::SkipReflectionMarch(cmd_list); },
  };
  custom_shaders[REFLECTION_COMBINE_HASH] = {
      .crc32 = REFLECTION_COMBINE_HASH,
      .on_draw = [](reshade::api::command_list* cmd_list) { return !divinity2::ray_tracing::ReplaceReflectionCombine(cmd_list); },
  };
  // The IBL diffuse passes (the sky's and the light probes'): Path-Traced Ambient's sky, the paths in their diffuse's place.
  for (const auto& pass : divinity2::ray_tracing::internal::AMBIENT_PASSES) {
    custom_shaders[pass.hash] = {
        .crc32 = pass.hash,
        .on_draw = [&pass](reshade::api::command_list* cmd_list) {
          divinity2::ray_tracing::OnAmbientPass(cmd_list, pass);
          return true;
        },
        .on_drawn = divinity2::ray_tracing::OnAmbientPassDrawn,
    };
  }
  // The sun shadow masks without code here (the replaced PCSS and 2048 PCF ones above): the rays' visibility in the
  // filter's place.
  for (const uint32_t hash : divinity2::ray_tracing::internal::SUN_MASK_SHADERS) {
    if (custom_shaders.contains(hash)) continue;
    custom_shaders[hash] = {
        .crc32 = hash,
        .on_draw = [](reshade::api::command_list* cmd_list) { return !divinity2::ray_tracing::ReplaceSunMask(cmd_list); },
    };
  }
  // Every sun shadow mask the game drew (not the rays'): Bend's screen-space shadows multiplied into it.
  for (const uint32_t hash : divinity2::ray_tracing::internal::SUN_MASK_SHADERS) {
    custom_shaders[hash].on_drawn = divinity2::screen_space::OnSunMaskDrawn;
  }
  for (const uint32_t hash : divinity2::ray_tracing::internal::AO_CHAIN_SHADERS) {
    custom_shaders[hash] = {
        .crc32 = hash,
        .on_draw = [](reshade::api::command_list* cmd_list) { return !divinity2::ray_tracing::SkipAmbientChain(cmd_list); },
    };
  }
  // GT-VBAO (screen_space.hpp) where the rays leave the chain drawn: PPSAO not drawn, the reinterleave its pass.
  custom_shaders[divinity2::screen_space::internal::SAO_SHADER].on_draw = [](reshade::api::command_list* cmd_list) {
    return !divinity2::ray_tracing::SkipAmbientChain(cmd_list) && !divinity2::screen_space::SkipSao(cmd_list);
  };
  custom_shaders[divinity2::screen_space::internal::REINTERLEAVE_SHADER].on_draw = [](reshade::api::command_list* cmd_list) {
    if (divinity2::ray_tracing::SkipAmbientChain(cmd_list)) return false;
    divinity2::screen_space::OnReinterleave(cmd_list);
    return true;
  };
  custom_shaders[divinity2::screen_space::internal::REINTERLEAVE_SHADER].on_drawn = divinity2::screen_space::OnReinterleaveDrawn;
  custom_shaders[divinity2::ray_tracing::internal::AO_BLUR_SHADER] = {
      .crc32 = divinity2::ray_tracing::internal::AO_BLUR_SHADER,
      .on_draw = [](reshade::api::command_list* cmd_list) { return !divinity2::ray_tracing::ReplaceAmbientBlur(cmd_list); },
  };
  custom_shaders[SMAA_WEIGHTS_HASH] = {
      .crc32 = SMAA_WEIGHTS_HASH,
      .on_draw = [](reshade::api::command_list* cmd_list) { return !divinity2::dlaa::SkipSmaaWeights(cmd_list); },
  };
  custom_shaders[FXAA_HASH] = {
      .crc32 = FXAA_HASH,
      .on_draw = [](reshade::api::command_list* cmd_list) { return !divinity2::dlaa::SkipFxaa(cmd_list); },
  };

  // The graphics page (twattila/graphics_page.hpp, Attila's): its anti-aliasing rows (feature_settings::AppendAa: DLSS
  // with its preset, Ray Reconstruction on the rays' guides, frame generation and Reflex; SMAA, CMAA2 and TAA stay
  // hidden), the rays' rows (rt_scene::AppendSettings), shown in Advanced (Settings Mode).
  twattila::feature_settings::AppendAa(&settings, &divinity2::dlaa::sliders, false, true, true);
  // The reflections' rows: OnLighting blends them into the IBL specular (the game's reflection pass, as the TW games').
  twattila::rt_scene::AppendSettings(&settings, &divinity2::ray_tracing::sliders, &divinity2::dlaa::sliders, false, true);
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RayTracedSkipShadowPass",
      .binding = &divinity2::ray_tracing::skip_shadow_maps,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 0.f,
      .label = "Skip the Game's Shadow Maps (Experimental)",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "With ray-traced shadows: nothing is drawn into the game's sun shadow maps, the rays replace them. Faster.",
      .labels = {"Off", "On"},
  });
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "GraphicsShadowMapSize",
      .binding = &shadow_map_size,
      .value_type = renodx::utils::settings::SettingValueType::INTEGER,
      .default_value = 0.f,
      .label = "Shadow Map Size",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "Sharper sun shadows at the game's highest Shadow Quality. More video memory.\n"
                 "Applies after a restart.",
      .labels = {"2048 (Game's)", "4096"},
      .on_change = [] { divinity2::shadow_map::Set(shadow_map_size != 0.f); },
  });
  // Global Illumination's rows (GT-VBGI's, lighting_settings'; Strength also the rays' and the paths'), the
  // screen-space search's off under the rays; GT-VBGI's own smoothing rows shown with it alone (the rays' bounce here
  // has its own resolve).
  auto& lighting_rows = divinity2::ray_tracing::lighting_rows;
  talesofarise::ue_light_bounce::AppendRows(&settings, &lighting_rows, [] { return divinity2::ray_tracing::sliders.light_bounce != 0.f; });
  for (auto* setting : settings) {
    if (setting->key == "light_bounce_strength") {
      setting->tooltip = "Lit ground and walls bounce their light and colour into nearby shadows.\n1: physically correct; 0: off.";
    }
    if (setting->key == "light_bounce_temporal" || setting->key == "light_bounce_denoise" || setting->key == "light_bounce_multi_bounce") {
      setting->is_visible = [] { return divinity2::ray_tracing::sliders.light_bounce == 0.f; };
    }
  }
  // Bend's rows (screen_space.hpp) but Softer Away from the Caster and the Debug View (the Total War sun shaders' own).
  twattila::feature_settings::AppendSss(&settings, &divinity2::screen_space::shadow_rows);
  std::erase_if(settings, [](renodx::utils::settings::Setting* setting) {
    if (setting->key != "ScreenSpaceShadowsDistanceSoftness" && setting->key != "ScreenSpaceShadowsDebugView") return false;
    delete setting;
    return true;
  });
  // GT-VBAO's rows (screen_space.hpp; the page's method slider writes ssao_mode).
  {
    using renodx::utils::settings::Setting;
    using renodx::utils::settings::SettingValueType;
    const std::string& section = twattila::feature_settings::AA_SECTION;
    settings.insert(settings.end(), {
                                        new Setting{
                                            .key = "ssao_mode",
                                            .binding = &lighting_rows.ssao_mode,
                                            .value_type = SettingValueType::INTEGER,
                                            .default_value = 0.f,
                                            .label = "Ambient Occlusion",
                                            .section = section,
                                            .labels = {"Game's", "GT-VBAO"},
                                        },
                                        new Setting{
                                            .key = "ssao_strength",
                                            .binding = &lighting_rows.ssao_strength,
                                            .default_value = 1.f,
                                            .label = "Strength",
                                            .section = section,
                                            .tooltip = "How dark it gets. 1: physically correct; higher: darker.",
                                            .min = 0.f,
                                            .max = 3.f,
                                            .format = "%.2f",
                                        },
                                        new Setting{
                                            .key = "ssao_radius",
                                            .binding = &lighting_rows.ssao_radius,
                                            .default_value = 1.f,
                                            .label = "Radius",
                                            .section = section,
                                            .tooltip = "How far it reaches. Larger: wider shading, heavier (raise Quality with it).",
                                            .min = 0.25f,
                                            .max = 4.f,
                                            .format = "%.2f m",
                                        },
                                        new Setting{
                                            .key = "ssao_thickness",
                                            .binding = &lighting_rows.ssao_thickness,
                                            .default_value = 0.1f,
                                            .label = "Thickness",
                                            .section = section,
                                            .min = 0.01f,
                                            .max = 1.f,
                                            .format = "%.2f m",
                                        },
                                        new Setting{
                                            .key = "ssao_quality",
                                            .binding = &lighting_rows.ssao_quality,
                                            .value_type = SettingValueType::INTEGER,
                                            .default_value = 1.f,
                                            .label = "Quality",
                                            .section = section,
                                            .tooltip = "Samples per direction. More: thin things still count at a large Radius. Heavier.",
                                            .labels = {"Normal (8)", "High (16)", "Ultra (32)", "64"},
                                        },
                                        new Setting{
                                            .key = "ssao_directions",
                                            .binding = &lighting_rows.ssao_directions,
                                            .value_type = SettingValueType::INTEGER,
                                            .default_value = 1.f,
                                            .label = "Directions",
                                            .section = section,
                                            .tooltip = "Directions searched around each pixel. More: less noise, heavier.",
                                            .labels = {"1", "2", "4", "8"},
                                        },
                                        new Setting{
                                            .key = "ssao_auto_thickness",
                                            .binding = &lighting_rows.ssao_auto_thickness,
                                            .value_type = SettingValueType::BOOLEAN,
                                            .default_value = 1.f,
                                            .label = "Auto Thickness",
                                            .section = section,
                                            .tooltip = "Guesses each object's thickness from its width, Thickness as the least:\n"
                                                       "thin poles stay thin, walls and pillars block fully.",
                                            .labels = {"Off", "On"},
                                        },
                                        new Setting{
                                            .key = "ssao_exact_depth",
                                            .binding = &lighting_rows.ssao_exact_depth,
                                            .value_type = SettingValueType::BOOLEAN,
                                            .default_value = 0.f,
                                            .label = "Exact Depth Samples (Experimental)",
                                            .section = section,
                                            .tooltip = twattila::lighting_settings::EXACT_DEPTH_TOOLTIP,
                                            .labels = {"Off", "On"},
                                        },
                                    });
  }
  twattila::graphics_page::SetRaysPresetDefaults(&settings);
  twattila::graphics_page::Apply(&settings, {.aa = &divinity2::dlaa::sliders,
                                             .sss = &divinity2::screen_space::shadow_rows,
                                             .rt = &divinity2::ray_tracing::sliders,
                                             .ssao_mode = &lighting_rows.ssao_mode,
                                             .light_bounce_strength = &lighting_rows.light_bounce_strength,
                                             .texts = &PAGE_TEXTS,
                                             .aa_methods = AA_METHODS,
                                             .has_scale_rows = false,
                                             .has_foliage_light = false,
                                             .rays_preset_as_attila = true,
                                             .path_ambient_tested = false,
                                             .rays_tested = false,
                                             .screen_space_tested = false,
                                             .has_fog_shadows = false,
                                             .every_row = false});
  const std::vector<std::string> page_sections = twattila::graphics_page::Sections();
  for (auto* setting : settings) {
    if (std::ranges::find(page_sections, setting->section) == page_sections.end()) continue;
    setting->is_visible = [shown = setting->is_visible] { return IsAdvancedSettings() && (shown == nullptr || shown()); };
  }
}

namespace {

bool attached = false;
bool addon_registered = false;

bool AttachAddon() {
  if (attached) return true;
  // Time Each Pass: before every other draw hook (a skipped draw still gets its stamp).
  twattila::pass_timing::Install("divinity2");

  if (!initialized) {
    ConfigureAddon();
    initialized = true;
  }
  reshade::register_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);  // peak nits
  reshade::register_event<reshade::addon_event::present>(OnPresent);
  divinity2::dlaa::Install();
  divinity2::screen_space::Install();
  // Frame generation's HUD-less frame through the swap chain shader, its constants at b10 (shared.h's shader_injection).
  twattila::frame_generation::Install(__swap_chain_proxy_vertex_shader_dx11, __swap_chain_proxy_pixel_shader_dx11, &shader_injection,
                                      sizeof(shader_injection), __fg_hdr10, 10);
  twattila::reflex::Install();

  // GT-VBGI joins Global Illumination: presets that had it off keep it off (SettingsRevision 2).
  talesofarise::ue_light_bounce::KeepSavedGiOff(2);
  // Auto Thickness on by default (ATN 2026-11-22): presets saved at the old default (off) take the new one, once.
  twattila::graphics_page::ClearSavedRows(3, {"ssao_auto_thickness", "light_bounce_auto_thickness"});
  renodx::utils::settings::Use(DLL_PROCESS_ATTACH, &settings, nullptr);
  twattila::test_hooks::Install(&settings, true, "[Divinity 2]");
  // With the saved row, before the game makes its shadows.
  divinity2::shadow_map::Install(shadow_map_size != 0.f);
  // A ray tracing row on at launch: its scene's shaders kept from the start (Specular Occlusion alone is none:
  // rt_scene::SettingsOf drops it).
  if (divinity2::ray_tracing::sliders.sun_shadows != 0.f || divinity2::ray_tracing::sliders.ambient_occlusion != 0.f
      || divinity2::ray_tracing::sliders.light_bounce != 0.f || divinity2::ray_tracing::sliders.reflections != 0.f) {
    divinity2::ray_tracing::Install();
  }
  // Before the swap chain mod (below): a removed device's chain let go, the no-frame limit and stall log after it, the
  // Output decided for each new chain (presets only: the game's own HDR10 chain stays; no flip chain let go before the
  // next).
  twattila::device_loss::Install();
  renodx::mods::swapchain::Use(DLL_PROCESS_ATTACH, &shader_injection);
  renodx::mods::shader::Use(DLL_PROCESS_ATTACH, custom_shaders, &shader_injection);
  // The fast draw dispatch with the resource upgrades' gate: attached after mods::shader (command_action).
  twattila::draw_dispatch::Use(DLL_PROCESS_ATTACH);
  // Last: after the swapchain mod's create_swapchain and every other destroy_device.
  twattila::device_loss::InstallLast();

  attached = true;
  return true;
}

void DetachAddon() {
  if (!attached) return;
  twattila::device_loss::Uninstall();
  twattila::test_hooks::Uninstall();
  reshade::unregister_event<reshade::addon_event::present>(OnPresent);
  talesofarise::frame_trace::Stop();
  reshade::unregister_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);  // peak nits
  divinity2::dlaa::Uninstall();
  divinity2::screen_space::Uninstall();
  divinity2::ray_tracing::Uninstall();
  divinity2::shadow_map::Uninstall();
  twattila::frame_generation::Uninstall();
  twattila::reflex::Uninstall();
  // The fast draw dispatch detached before mods::shader (command_action).
  twattila::draw_dispatch::Use(DLL_PROCESS_DETACH);
  renodx::mods::shader::Use(DLL_PROCESS_DETACH, custom_shaders, &shader_injection);
  renodx::mods::swapchain::Use(DLL_PROCESS_DETACH, &shader_injection);
  renodx::utils::settings::Use(DLL_PROCESS_DETACH, &settings, nullptr);
  twattila::pass_timing::Uninstall();
  attached = false;
}

}  // namespace

extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon_module, HMODULE) {
  if (!addon_registered) {
    if (!reshade::register_addon(addon_module)) return false;
    addon_registered = true;
  }
  return AttachAddon();
}

extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon_module, HMODULE) {
  DetachAddon();
  // After its users are unregistered (dlaa_bridge.hpp: never from DllMain, it waits for the helper's watcher thread).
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
      // ReShade calls AddonUninit before an explicit unload. During process termination, no calls into ReShade or RenoDX
      // under the loader lock.
      if (lpv_reserved == nullptr && addon_registered) {
        reshade::unregister_addon(h_module);
        addon_registered = false;
      }
      break;
  }

  return TRUE;
}
