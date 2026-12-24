// The DLSS rows (R-2382, R-2387; feature_settings.hpp, graphics_page.hpp), CPU only. Bars (12-21 22:0x, before the first run):
// D1 every value saved before (DLSS Mode 0-6, DLSS Preset 0-2) gives the share, the mode and the preset it gave; Ultra Quality
//    keeps 77 % with NGX's mode beside it; NVIDIA's (3) is NGX's Default, its rules at the guide's preset for the mode.
// D2 Auto (7, new): NVIDIA's table by the display's size [NV: RTX UI Developer Guidelines]: Quality at 1080p and 1440p,
//    Performance at 4K, Ultra Performance above; FSR takes the share alone.
// D3 a mode NGX gives no size for is not offered; Ultra Quality and Custom stay; all while the sizes are not known, and
//    under FSR.
// D4 the page: Attila's DLSS Mode has 8 values (default 0), a game without has_dlss_auto 7; DLSS Input and DLSS Sharpness 0 by
//    default, only where asked for; DLSS Input (12-22: it could only be seen behind a hidden test switch) shown whenever DLSS is
//    picked, its values DLSS's place and colour: before the tone mapper, after it linear, after it the root; FSR's place its own.
// D5 a game without the DLSS Input row keeps the square root after the tone mapper.
// D6 (12-24) Sharper Ground, which Attila 64 alone has: under Anti-Aliasing and Upscaling, always shown, above More Options.
// D7 (12-24, OLD25 S1) Grass Shadow Fix, NRD's: greyed while Ray Reconstruction denoises, not where it is only chosen (nothing ray-traced,
//    its DLL missing, DLSS refused).
// D8 (12-24, OLD25 S2) one Custom Render Scale, shown under Custom alone; the live slider of its key, which made the upscaler start again
//    at each step of a pull, is not drawn.
// D9 (12-24, OLD25 S4, OLD26 S1) no row the page forgot: Page::Finish puts those behind the last section's empty line, always open
//    (a note without a key is no row: it shows by its own condition).
// D10 (12-24, OLD25 S5) every label's percent sign twice: a slider's labels are formats, a lone sign is not shown.
// D11 (12-24, OLD25 S6) Frame Rate Limit: 0 off, never below 20.
#define ImTextureID ImU64  // as the add-ons, before ReShade's header: ImGui through its function table

#include <windows.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/graphics_page.hpp"

namespace aa = twattila::anti_aliasing;
namespace bridge_api = twattila::dlaa_bridge;
namespace feature = twattila::feature_settings;
namespace feed = twattila::upscaler_feed;
namespace page = twattila::graphics_page;
using Setting = renodx::utils::settings::Setting;

extern "C" __declspec(dllexport) const char* const NAME = "DLSS rows test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}

static int failures = 0;
static void Check(bool passed, const std::string& what) {
  std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
  failures += (passed ? 0 : 1);
}

static std::vector<Setting*> Rows(feature::AaSliders* sliders, page::Bindings bindings) {
  static feature::SssSliders shadows = {};
  static twattila::rt_scene::Sliders rays = {};
  static float ssao_mode = 1.f;
  static float strength = 1.f;
  static float hierarchical = 0.f;
  static float sharper_ground = 0.f;
  std::vector<Setting*> settings;
  feature::AppendSss(&settings, &shadows);
  feature::AppendAa(&settings, sliders, true, true);
  twattila::rt_scene::AppendSettings(&settings, &rays, sliders, true, true, feature::AA_SECTION, &strength);
  settings.push_back(new Setting{.key = "ssao_sky", .value_type = renodx::utils::settings::SettingValueType::BOOLEAN, .section = twattila::lighting_settings::AO_SECTION});
  settings.push_back(new Setting{.key = "SharperGround", .binding = &sharper_ground, .value_type = renodx::utils::settings::SettingValueType::BOOLEAN, .section = feature::AA_SECTION});
  bindings.aa = sliders;
  bindings.sss = &shadows;
  bindings.rt = &rays;
  bindings.ssao_mode = &ssao_mode;
  bindings.light_bounce_strength = &strength;
  bindings.ssr_hierarchical = &hierarchical;
  bindings.every_row = false;
  page::Apply(&settings, bindings);
  return settings;
}

int main() {
  const auto display = [](uint32_t width, uint32_t height) { aa::internal::display_size.store((uint64_t{width} << 32) | height); };
  display(3840, 2160);
  // D1. What the rows gave before this change (feature_settings.hpp at 215aaff25).
  constexpr std::array<float, 7> SHARES = {1.f, 0.77f, 2.f / 3.f, 0.58f, 0.5f, 1.f / 3.f, 0.41f};
  constexpr std::array<std::optional<bridge_api::RenderSizesMode>, 7> MODES = {
      bridge_api::RENDER_SIZES_DLAA, bridge_api::RENDER_SIZES_ULTRA_QUALITY, bridge_api::RENDER_SIZES_QUALITY, bridge_api::RENDER_SIZES_BALANCED,
      bridge_api::RENDER_SIZES_PERFORMANCE, bridge_api::RENDER_SIZES_ULTRA_PERFORMANCE, std::nullopt};
  constexpr std::array<uint32_t, 4> PRESETS = {feed::PRESET_K, feed::PRESET_M, feed::PRESET_L, feed::PRESET_DEFAULT};
  // The guide's for each mode; Custom's 41 % is closest to Ultra Performance.
  constexpr std::array<uint32_t, 7> NVIDIA = {feed::PRESET_K, feed::PRESET_K, feed::PRESET_K, feed::PRESET_K, feed::PRESET_M, feed::PRESET_L, feed::PRESET_L};
  bool kept = true;
  for (size_t mode = 0; mode < SHARES.size(); ++mode) {
    for (size_t preset = 0; preset < PRESETS.size(); ++preset) {
      const aa::Settings settings = feature::AaSettings(
          {.method = 5.f, .dlaa_preset = static_cast<float>(preset), .dlss_mode = static_cast<float>(mode), .render_scale = 41.f});
      kept = kept && settings.render_scale == SHARES[mode] && settings.dlss_mode == MODES[mode] && settings.dlaa_preset == PRESETS[preset]
             && feed::NamedPreset(settings.dlaa_preset, settings.render_scale) == (preset == 3 ? NVIDIA[mode] : PRESETS[preset]);
    }
  }
  Check(kept, "D1 DLSS Mode 0-6 with DLSS Preset 0-3: the share, the mode and the preset of before");
  // D2.
  struct Size {
    uint32_t width;
    uint32_t height;
    bridge_api::RenderSizesMode mode;
    float share;
  };
  for (const Size& size : {Size{1920, 1080, bridge_api::RENDER_SIZES_QUALITY, 2.f / 3.f}, Size{2560, 1440, bridge_api::RENDER_SIZES_QUALITY, 2.f / 3.f},
                           Size{3440, 1440, bridge_api::RENDER_SIZES_PERFORMANCE, 0.5f}, Size{3840, 2160, bridge_api::RENDER_SIZES_PERFORMANCE, 0.5f},
                           Size{7680, 4320, bridge_api::RENDER_SIZES_ULTRA_PERFORMANCE, 1.f / 3.f}, Size{0, 0, bridge_api::RENDER_SIZES_DLAA, 1.f}}) {
    display(size.width, size.height);
    const aa::Settings dlss = feature::AaSettings({.method = 5.f, .dlss_mode = 7.f});
    const aa::Settings fsr = feature::AaSettings({.method = 6.f, .dlss_mode = 7.f});
    Check(dlss.dlss_mode == size.mode && dlss.render_scale == size.share && !fsr.dlss_mode && fsr.render_scale == size.share,
          "D2 Auto at " + std::to_string(size.width) + " x " + std::to_string(size.height));
  }
  display(3840, 2160);
  // D3.
  const feature::AaSliders dlss = {.method = 5.f};
  const auto offered = [](const feature::AaSliders& sliders) {
    std::string modes;
    for (size_t mode = 0; mode <= feature::CUSTOM_MODE; ++mode) modes += feature::OffersMode(sliders, mode) ? '1' : '0';
    return modes;
  };
  Check(offered(dlss) == "1111111", "D3 no answer of NGX's yet: every mode offered");
  const auto block = std::make_unique<bridge_api::Shared>();
  auto& bridge = bridge_api::bridge;
  bridge.shared = block.get();
  bridge.width = 3840;
  bridge.height = 2160;
  block->render_sizes_output_width = 3840;
  block->render_sizes_output_height = 2160;
  block->render_sizes_known = 1u << bridge_api::RENDER_SIZES_DLSS;
  for (auto& size : block->render_sizes[bridge_api::RENDER_SIZES_DLSS]) size = {.width = 1920, .height = 1080};
  block->render_sizes[bridge_api::RENDER_SIZES_DLSS][bridge_api::RENDER_SIZES_BALANCED] = {};
  const std::string modes = offered(dlss);
  const std::string other = offered({.method = 6.f});
  const std::string reconstructing = offered({.method = 5.f, .ray_reconstruction = 1.f});
  bridge.shared = nullptr;
  bridge.width = 0;
  bridge.height = 0;
  Check(modes == "1110111", "D3 Balanced without a size: not offered (" + modes + "), Ultra Quality without one still is");
  Check(other == "1111111" && reconstructing == "1111111", "D3 FSR, and Ray Reconstruction before its own answer: every mode offered");
  // D4.
  feature::AaSliders sliders;
  const auto find = [](const std::vector<Setting*>& settings, const char* key) -> const Setting* {
    const auto found = std::ranges::find_if(settings, [&](const Setting* setting) { return setting->key == key; });
    return found == settings.end() ? nullptr : *found;
  };
  const auto attila = Rows(&sliders, {.has_dlss_auto = true, .has_dlss_input = true, .has_dlss_sharpness = true});
  const Setting* mode = find(attila, "AntiAliasingDlssMode");
  const Setting* input = find(attila, "AntiAliasingDlssInput");
  const Setting* sharpness = find(attila, "AntiAliasingDlssSharpness");
  Check(mode != nullptr && mode->labels.size() == 8 && mode->labels[7] == "Auto" && mode->default_value == 0.f, "D4 DLSS Mode: Auto is value 7, the default stays 0");
  Check(input != nullptr && input->default_value == 0.f && input->labels == std::vector<std::string>{"Before Tone Mapping", "After, Linear", "After, Square Root"},
        "D4 DLSS Input: NVIDIA's place by default");
  Check(sharpness != nullptr && sharpness->default_value == 0.f && sharpness->max == 1.f, "D4 DLSS Sharpness: 0 by default");
  sliders.method = 5.f;
  aa::internal::before_tone_map.store(true);
  const bool shown_before = input != nullptr && input->is_visible();
  aa::internal::before_tone_map.store(false);
  const bool shown_after = input != nullptr && input->is_visible();
  sliders.method = 6.f;
  const bool shown_fsr = input != nullptr && input->is_visible();
  Check(shown_before && shown_after && !shown_fsr, "D4 DLSS Input shown under DLSS, wherever it runs, and only there");
  const auto place = [](float method, float value) {
    const aa::Settings settings = feature::AaSettings({.method = method, .dlss_input = value});
    return std::pair{settings.before_tone_map, settings.tone_mapped_root};
  };
  Check(place(5.f, 0.f) == std::pair{true, false} && place(5.f, 1.f) == std::pair{false, false} && place(5.f, 2.f) == std::pair{false, true}
            && place(6.f, 1.f).first && place(7.f, 2.f).first,
        "D4 DLSS Input's values: before the tone mapper; after it, linear; after it, the root; FSR and XeSS keep their place");
  const auto plain = Rows(&sliders, {});
  const Setting* plain_mode = find(plain, "AntiAliasingDlssMode");
  Check(plain_mode != nullptr && plain_mode->labels.size() == 7 && find(plain, "AntiAliasingDlssInput") == nullptr
            && find(plain, "AntiAliasingDlssSharpness") == nullptr,
        "D4 another game's page: seven modes, none of the new rows");
  // D5.
  const aa::Settings unasked = feature::AaSettings(feature::AaSliders{});
  Check(unasked.tone_mapped_root && unasked.dlss_sharpness == 0.f, "D5 without the row: the square root, no sharpening");
  // D6.
  const auto ground = std::ranges::find_if(attila, [](const Setting* setting) { return setting->key == "SharperGround"; });
  const auto more = std::ranges::find_if(attila, [](const Setting* setting) { return setting->label.starts_with("More Options"); });
  bool is_shown = ground != attila.end();
  for (const float method : {0.f, 5.f, 6.f}) {
    sliders.method = method;
    is_shown = is_shown && (*ground)->is_visible();
  }
  Check(is_shown && (*ground)->section == page::AA_SECTION && more != attila.end() && ground < more, "D6 Sharper Ground: under Anti-Aliasing and Upscaling, always shown, above More Options");
  // D7.
  const Setting* grass_fix = find(attila, "RayTracedGrassShadowFix");
  sliders.method = 5.f;
  sliders.ray_reconstruction = 2.f;
  const bool fix_chosen = grass_fix != nullptr && grass_fix->is_enabled();
  bridge.reconstructing = true;
  const bool fix_running = grass_fix != nullptr && grass_fix->is_enabled();
  bridge.reconstructing = false;
  Check(fix_chosen && !fix_running, "D7 Grass Shadow Fix greyed while Ray Reconstruction denoises, not where it is only chosen");
  // D8.
  const auto scales_shown = [&](float dlss_mode) {
    sliders.dlss_mode = dlss_mode;
    return std::ranges::count_if(attila, [](const Setting* setting) { return setting->label == "Custom Render Scale" && setting->is_visible(); });
  };
  const Setting* live_scale = find(attila, "AntiAliasingRenderScale");
  sliders.method = 5.f;
  const auto under_custom = scales_shown(static_cast<float>(feature::CUSTOM_MODE));
  const bool live_hidden = live_scale != nullptr && !live_scale->is_visible();
  const auto under_quality = scales_shown(2.f);
  sliders.dlss_mode = 0.f;
  Check(under_custom == 1 && under_quality == 0 && live_hidden, "D8 one Custom Render Scale, applied when let go, under Custom alone");
  // D9.
  std::string forgotten;
  for (auto setting = attila.rbegin(); setting != attila.rend(); ++setting) {
    if ((*setting)->section != page::RT_SECTION) continue;
    if ((*setting)->value_type == renodx::utils::settings::SettingValueType::TEXT && (*setting)->label.empty()) break;
    if (!(*setting)->key.empty()) forgotten += " " + (*setting)->key;
  }
  Check(forgotten.empty(), "D9 no row left over behind the last section:" + (forgotten.empty() ? std::string(" none") : forgotten));
  // D10.
  std::string lone;
  for (const Setting* setting : attila) {
    for (const std::string& label : setting->labels) {
      for (size_t at = label.find('%'); at != std::string::npos; at = label.find('%', at + 2)) {
        if (at + 1 == label.size() || label[at + 1] != '%') lone += " " + label;
      }
    }
  }
  Check(lone.empty() && mode != nullptr && mode->labels[2] == "Quality (66.7%%)", "D10 every label's percent sign is shown:" + (lone.empty() ? std::string(" all") : lone));
  // D11.
  const auto limit = [](float value) { return feature::AaSettings({.frame_limit = value}).frame_limit; };
  Check(limit(0.f) == 0u && limit(1.f) == 20u && limit(19.f) == 20u && limit(60.f) == 60u && limit(240.f) == 240u, "D11 Frame Rate Limit: 0 off, else at least 20");
  std::printf(failures == 0 ? "DLSS ROWS: ALL PASSED\n" : "DLSS ROWS: %d FAILED\n", failures);
  return failures;
}
