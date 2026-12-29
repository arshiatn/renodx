// NVIDIA room: none: rows of the page, no picture.
// The DLSS rows (R-2382, R-2387; feature_settings.hpp, graphics_page.hpp), CPU only. Bars (12-21 22:0x, before the first run):
// D1 every value saved before (DLSS Mode 0-6, DLSS Preset 0-2) gives the share, the mode and the preset it gave; Ultra Quality
//    keeps 77 % with NGX's mode beside it; NVIDIA's (3) is NGX's Default, its rules at the guide's preset for the mode.
// D2 Auto (7, new): NVIDIA's table by the display's size [NV: RTX UI Developer Guidelines]: Quality at 1080p and 1440p,
//    Performance at 4K, Ultra Performance above; FSR takes the share alone.
// D3 a mode NGX gives no size for is not offered; Ultra Quality and Custom stay; all while the sizes are not known, and
//    under FSR. The sizes are the running model's (12-26): Ray Reconstruction is chosen by default and rests without rays.
// D4 the page: Attila's DLSS Mode has 8 values (default 0), a game without has_dlss_auto 7; DLSS Input and DLSS Sharpness 0 by
//    default, only where asked for; DLSS Input (12-22: it could only be seen behind a hidden test switch) shown whenever DLSS is
//    picked, its values DLSS's place and colour: before the tone mapper, after it linear, after it the root; FSR's place its own.
//    DLSS / XeSS Sharpness (12-29) shown while DLSS or XeSS runs, never with FSR (it sharpens by itself) or without an upscaler.
// D5 a game without the DLSS Input row keeps the square root after the tone mapper.
// D6 (12-24) Sharper Ground, which Attila 64 alone has: under Anti-Aliasing and Upscaling, always shown, above More Options.
// D7 (12-24) whatever DLSS Input says, FSR, XeSS and FSR in a refused DLSS's place ask for the place before the tone mapper (they
//    take it in a game whose readers of the lit scene are installed); DLSS only at Before.
// D8 (12-25) other cards. Without DXR 1.1 (the helper's NO_RAY_TRACING): no ray-traced effect asked for, one line under each of
//    the four methods and no other reason beside it (without an upscaler either), no scene for a game's own Settings; with it no such
//    line. DLSS refused: Ray Reconstruction counts as off,
//    the page says why FSR runs, FSR Sharpening is shown and DLSS / XeSS Sharpness is not. The rows of swaying copies (Mega Geometry's) under
//    More Options on NVIDIA alone. (12-29) The rows of the
//    game's shadow maps with Ray-Traced Shadows chosen: hidden while the rays run, shown where none can (no upscaler, the card).
// D10 (12-24, OLD25 S2) one Custom Render Scale, shown under Custom alone; the live slider of its key, which made the upscaler start again
//    at each step of a pull, is not drawn.
// D11 (12-24, OLD25 S4, OLD26 S1) no row the page forgot: Page::Finish puts those behind the last section's empty line, always open
//    (a note without a key is no row: it shows by its own condition).
// D12 (12-24, OLD25 S5) every label's percent sign twice: a slider's labels are formats, a lone sign is not shown.
// D13 (12-24, OLD25 S6) Frame Rate Limit: 0 off, never below 20.
// D14 (12-24) Texture LOD Bias in the games that own their Resolution Scale (Rome Remastered, both Divinity games: AppendAa without
//    render_scale, with motion_view): made once, default 2 (Sharper), on the page under More Options while an upscaler runs; the
//    rows of a game with render_scale stay the same with and without motion_view.
// D16 (12-25) DLSS refused in a game that owns its scale (Warhammer III, Rome Remastered): FSR until that scale is another one.
// D17 (12-29) AMD Anti-Lag 2 on a Radeon, with ReShade's menu open (it pauses frame generation): the row where AMD's driver takes it, in a
//    game that has it, off by default; Frame Rate Limit shown where Anti-Lag 2 holds it in play, not with FSR's Frame Generation chosen,
//    again where that failed.
// D18 (12-29, R-2402) Smooth Battle Behind HUD and See-Through Panels, under More Options: shown with DLSS's and FSR's Frame Generation, not with
//    XeSS's; to be set with FSR without HUD Recomposition too, with DLSS only with it; the panels' row only while the first is on.
// D19 (12-29, R-3741) Shine Detail (RTX Remix), addon.cpp's own row: off by default, under More Options while Ray Reconstruction is chosen and only
//    then, set by no level of RT/PT Quality.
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
#include <tuple>
#include <vector>

#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/graphics_page.hpp"

static float shine_detail_row = 0.f;
#include "shine_detail_row.inc"  // run.ps1, from addon.cpp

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

static twattila::rt_scene::Sliders ray_sliders = {};
static twattila::rt_scene::Sliders& rays = ray_sliders;

static std::vector<Setting*> Rows(feature::AaSliders* sliders, page::Bindings bindings, bool render_scale = true) {
  static feature::SssSliders shadows = {};
  static float ssao_mode = 1.f;
  static float strength = 1.f;
  static float hierarchical = 0.f;
  static float sharper_ground = 0.f;
  std::vector<Setting*> settings;
  feature::AppendSss(&settings, &shadows);
  feature::AppendAa(&settings, sliders, render_scale, render_scale, !render_scale);
  twattila::rt_scene::AppendSettings(&settings, &ray_sliders, sliders, true, true, feature::AA_SECTION, &strength);
  settings.push_back(new Setting{.key = "ssao_sky", .value_type = renodx::utils::settings::SettingValueType::BOOLEAN, .section = twattila::lighting_settings::AO_SECTION});
  settings.push_back(new Setting{.key = "GraphicsShadowMapSize", .value_type = renodx::utils::settings::SettingValueType::INTEGER, .section = "Graphics (Experimental)"});
  settings.push_back(new Setting{.key = "SharperGround", .binding = &sharper_ground, .value_type = renodx::utils::settings::SettingValueType::BOOLEAN, .section = feature::AA_SECTION});
  bindings.aa = sliders;
  bindings.sss = &shadows;
  bindings.rt = &ray_sliders;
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
  bridge.input_width = 3840;
  bridge.input_height = 2160;
  block->render_sizes_output_width = 3840;
  block->render_sizes_output_height = 2160;
  block->render_sizes_known = 1u << bridge_api::RENDER_SIZES_DLSS;
  for (auto& size : block->render_sizes[bridge_api::RENDER_SIZES_DLSS]) size = {.width = 1920, .height = 1080};
  block->render_sizes[bridge_api::RENDER_SIZES_DLSS][bridge_api::RENDER_SIZES_BALANCED] = {};
  const std::string modes = offered(dlss);
  const std::string other = offered({.method = 6.f});
  const std::string resting = offered({.method = 5.f, .ray_reconstruction = 1.f});
  bridge.reconstructing = true;
  const std::string reconstructing = offered({.method = 5.f, .ray_reconstruction = 1.f});
  bridge.reconstructing = false;
  bridge.shared = nullptr;
  bridge.width = 0;
  bridge.height = 0;
  bridge.input_width = 0;
  bridge.input_height = 0;
  Check(modes == "1110111", "D3 Balanced without a size: not offered (" + modes + "), Ultra Quality without one still is");
  Check(other == "1111111" && reconstructing == "1111111", "D3 FSR, and Ray Reconstruction before its own answer: every mode offered");
  Check(resting == modes, "D3 Ray Reconstruction chosen, nothing ray-traced: DLSS's own modes");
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
  Check(sharpness != nullptr && sharpness->default_value == 0.f && sharpness->max == 1.f, "D4 DLSS / XeSS Sharpness: 0 by default");
  std::string sharpness_shown;
  std::string sharpens;
  for (int method = 0; method < 8; ++method) {
    sliders.method = static_cast<float>(method);
    sharpness_shown += (sharpness != nullptr && sharpness->is_visible()) ? '1' : '0';
    sharpens += aa::HostSharpens(static_cast<aa::Method>(method)) ? '1' : '0';
  }
  Check(sharpness_shown == "00000101" && sharpens == sharpness_shown, "D4 DLSS / XeSS Sharpness: shown and run with DLSS and XeSS alone (" + sharpness_shown + ", " + sharpens + ")");
  const Setting* reconstruction = find(attila, "AntiAliasingRayReconstruction");
  Check(reconstruction != nullptr && reconstruction->default_value == 1.f && reconstruction->labels == std::vector<std::string>{"Off", "NVIDIA's Default", "F"},
        "D4 DLSS Ray Reconstruction: NVIDIA's Default by default");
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
  bool is_placed = true;
  for (const float input : {0.f, 1.f, 2.f}) {
    for (const float method : {5.f, 6.f, 7.f}) {
      is_placed = is_placed && feature::AaSettings({.method = method, .dlss_input = input}).before_tone_map == (method != 5.f || input == 0.f);
    }
    bridge_api::bridge.dlss_refusal.refused = bridge_api::DLSS_REFUSED_START;
    const aa::Settings refused = feature::AaSettings({.method = 5.f, .dlss_input = input});
    bridge_api::bridge.dlss_refusal.refused = 0;
    is_placed = is_placed && refused.method == aa::Method::FSR && refused.before_tone_map;
  }
  Check(is_placed, "D7 FSR, XeSS and a refused DLSS: before the tone mapper at every DLSS Input; DLSS only at Before");
  // D8. More Options opened, as drawn.
  imgui_function_table drawn = {};
  drawn.PushStyleColor2 = [](ImGuiCol, const ImVec4&) {};
  drawn.PopStyleColor = [](int) {};
  drawn.TreeNodeEx = [](const char*, ImGuiTreeNodeFlags) { return true; };
  imgui_function_table_instance() = &drawn;
  const auto other_cards = Rows(&sliders, {.unified = true});
  for (Setting* const setting : other_cards) {
    if (setting->label.starts_with("More Options")) setting->on_draw();
  }
  const auto lines = [&](const char* part) {
    return std::ranges::count_if(other_cards, [&](const Setting* setting) { return setting->label.find(part) != std::string::npos && setting->is_visible(); });
  };
  ray_sliders.sun_shadows = ray_sliders.ambient_occlusion = ray_sliders.reflections = ray_sliders.path_ambient = ray_sliders.unified = 1.f;
  ray_sliders.light_bounce = 2.f;
  sliders.method = 6.f;
  const auto asked = [&] {
    const auto settings = twattila::rt_scene::SettingsOf(ray_sliders, sliders, 1.f);
    return settings.sun_shadows || settings.ambient_occlusion || settings.light_bounce || settings.path_tracing || settings.reflections || settings.local_lights;
  };
  const bool asked_before = asked();
  const auto refusals_before = lines("can't trace rays");
  const auto reasons_nrd = lines("ReSTIR PT needs");
  ray_sliders.denoiser = 0.f;  // without Ray Reconstruction ReSTIR PT needs the row at NRD, its default
  const auto reasons_before = lines("ReSTIR PT needs");
  bridge.rays_refused = true;
  Check(asked_before && refusals_before == 0 && reasons_nrd == 0 && reasons_before == 1, "D8 a card with rays: they are asked for, no line of a refusal");
  Check(!asked() && lines("can't trace rays") == 4 && lines("ReSTIR PT needs") == 0,
        "D8 a card without rays: none asked for, one line under each of the four methods and no other reason beside it");
  ray_sliders.denoiser = 1.f;
  // Without an upscaler too: the card's reason alone. And the games that build their Settings themselves (Shogun 2, Ryse, R.U.S.E.).
  sliders.method = 4.f;
  Check(lines("can't trace rays") == 4 && lines("need an upscaler") == 0, "D8 a card without rays, no upscaler: the card's reason alone");
  twattila::rt_scene::internal::runtime.settings = {.sun_shadows = true, .specular_occlusion = true};
  const bool scene_refused = twattila::rt_scene::internal::Enabled();
  bridge.rays_refused = false;
  Check(lines("need an upscaler") == 4 && lines("can't trace rays") == 0, "D8 a card with rays, no upscaler: the upscaler's reason alone");
  Check(!scene_refused && twattila::rt_scene::internal::Enabled(), "D8 rays asked for by a game's own Settings: no scene for a card without them");
  const Setting* const map_size = find(other_cards, "GraphicsShadowMapSize");
  const auto maps_shown = [&](float method, bool rays_refused) {
    sliders.method = method;
    bridge.rays_refused = rays_refused;
    const bool shown = map_size != nullptr && map_size->is_visible();
    bridge.rays_refused = false;
    return shown;
  };
  Check(!maps_shown(6.f, false) && maps_shown(0.f, false) && maps_shown(6.f, true),
        "D8 Ray-Traced Shadows chosen: Shadow Map Size hidden while the rays run, shown without an upscaler and on a card without rays");
  sliders.method = 5.f;
  sliders.ray_reconstruction = 1.f;
  const bool reconstructs = feature::Reconstructing(sliders);
  bridge.reconstructing = reconstructs;  // as Update sets it, while the rays run
  const auto reasons_dlss = lines("DLSS can't start");
  const Setting* const denoiser = find(other_cards, "RayTracingDenoiser");
  const bool denoiser_before = denoiser != nullptr && denoiser->is_visible();
  static_cast<void>(feature::AaSettings(sliders));  // as every frame: Ray Reconstruction is no new choice behind the refusal (DlssRefused)
  bridge.dlss_refusal.refused = bridge_api::DLSS_REFUSED_START;
  bridge.reconstructing = feature::Reconstructing(sliders);
  Check(reconstructs && reasons_dlss == 0 && !feature::Reconstructing(sliders) && lines("DLSS can't start") == 1
            && denoiser != nullptr && !denoiser_before && denoiser->is_visible(),
        "D8 DLSS refused: Ray Reconstruction is off, the denoiser's row and one line on the page");
  const Setting* const fsr_sharpening = find(attila, "AntiAliasingFsrSharpening");
  Check(sharpness != nullptr && !sharpness->is_visible() && fsr_sharpening != nullptr && fsr_sharpening->is_visible(),
        "D8 DLSS refused, FSR in its place: FSR Sharpening shown, DLSS / XeSS Sharpness not");
  bridge.dlss_refusal.refused = 0;
  Check(sharpness != nullptr && sharpness->is_visible() && fsr_sharpening != nullptr && !fsr_sharpening->is_visible(), "D8 DLSS runs: the other way round");
  const auto refusals_while_it_runs = lines("Ray Reconstruction does not run");
  bridge.rr_refused = true;
  const auto refusals_chosen = lines("Ray Reconstruction does not run");
  sliders.ray_reconstruction = 0.f;
  Check(refusals_while_it_runs == 0 && refusals_chosen == 1 && lines("Ray Reconstruction does not run") == 0,
        "D8 Ray Reconstruction refused: one line on the page, none while it is not chosen");
  bridge.rr_refused = false;
  sliders.ray_reconstruction = 1.f;
  // The rows' own conditions (rt_scene.hpp sway_in_scene, grass_placed, grass_in_scene): swaying trees and placed grass in the scene.
  static constexpr std::array<uint8_t, 1> ROWS_VERSION = {};
  static const std::array<twattila::rt_scene::SceneShader, 2> PLANTS = {
      {{.rows_shader = ROWS_VERSION, .foliage = true}, {.rows_shader = ROWS_VERSION, .grass = true}}};
  twattila::rt_scene::internal::scene_shaders = PLANTS;
  for (const auto& [vendor, name, shown] : {std::tuple{0x10DEu, "NVIDIA", true}, std::tuple{0x1002u, "AMD", false}, std::tuple{0x8086u, "Intel", false}}) {
    bridge_api::gpu_vendor = vendor;
    bool as_expected = true;
    for (const char* const key : {"RayTracedGrassSway", "RayTracedSwayRange", "RayTracedOffScreenSway"}) {
      const Setting* const row = find(other_cards, key);
      as_expected = as_expected && row != nullptr && row->is_visible() == shown;
    }
    const Setting* const range = find(other_cards, "RayTracedGrassShadowRange");
    Check(as_expected && range != nullptr && range->is_visible(), std::string("D8 the swaying shadows' rows on ") + name);
  }
  // D10.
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
  Check(under_custom == 1 && under_quality == 0 && live_hidden, "D10 one Custom Render Scale, applied when let go, under Custom alone");
  // D11.
  std::string forgotten;
  for (auto setting = attila.rbegin(); setting != attila.rend(); ++setting) {
    if ((*setting)->section != page::RT_SECTION) continue;
    if ((*setting)->value_type == renodx::utils::settings::SettingValueType::TEXT && (*setting)->label.empty()) break;
    if (!(*setting)->key.empty()) forgotten += " " + (*setting)->key;
  }
  Check(forgotten.empty(), "D11 no row left over behind the last section:" + (forgotten.empty() ? std::string(" none") : forgotten));
  // D12.
  std::string lone;
  for (const Setting* setting : attila) {
    for (const std::string& label : setting->labels) {
      for (size_t at = label.find('%'); at != std::string::npos; at = label.find('%', at + 2)) {
        if (at + 1 == label.size() || label[at + 1] != '%') lone += " " + label;
      }
    }
  }
  Check(lone.empty() && mode != nullptr && mode->labels[2] == "Quality (66.7%%)", "D12 every label's percent sign is shown:" + (lone.empty() ? std::string(" all") : lone));
  // D13.
  const auto limit = [](float value) { return feature::AaSettings({.frame_limit = value}).frame_limit; };
  Check(limit(0.f) == 0u && limit(1.f) == 20u && limit(19.f) == 20u && limit(60.f) == 60u && limit(240.f) == 240u, "D13 Frame Rate Limit: 0 off, else at least 20");
  {
  // D14.
  const auto keys = [](bool render_scale, bool motion_view) {
    static feature::AaSliders own;
    std::vector<Setting*> settings;
    feature::AppendAa(&settings, &own, render_scale, true, motion_view);
    std::vector<std::string> names;
    for (const Setting* setting : settings) names.push_back(setting->key);
    return names;
  };
  const std::vector<std::string> own_scale = keys(false, true);
  Check(std::ranges::count(own_scale, "AntiAliasingTextureLodBias") == 1 && std::ranges::count(own_scale, "AntiAliasingDlssMode") == 0,
        "D14 a game with its own Resolution Scale: Texture LOD Bias once, no DLSS Mode");
  Check(std::ranges::count(keys(true, true), "AntiAliasingTextureLodBias") == 1 && keys(true, true) == keys(true, false),
        "D14 a game with render_scale: the same rows in the same order");
  // The page of such a game, its More Options opened.
  static bool open = false;
  static const imgui_function_table drawn = [] {
    imgui_function_table table = {};
    table.PushStyleColor2 = [](ImGuiCol, const ImVec4&) {};
    table.PopStyleColor = [](int) {};
    table.TreeNodeEx = [](const char*, ImGuiTreeNodeFlags) { return open; };
    return table;
  }();
  imgui_function_table_instance() = &drawn;
  const auto draw_more_options = [](const std::vector<Setting*>& settings, bool opened) {
    open = opened;
    for (const Setting* setting : settings) {
      if (setting->label.starts_with("More Options")) setting->on_draw();
    }
  };
  const auto owned = Rows(&sliders, {.has_scale_rows = false, .lod_bias_at_game_scale = true}, false);
  const Setting* bias = find(owned, "AntiAliasingTextureLodBias");
  sliders.method = 5.f;
  draw_more_options(owned, false);  // D8 left them open: one state for every page
  const bool bias_closed = bias != nullptr && bias->is_visible();
  draw_more_options(owned, true);
  const bool bias_shown = bias != nullptr && bias->is_visible() && bias->is_enabled();
  sliders.method = 0.f;
  const bool bias_without = bias != nullptr && bias->is_visible();
  Check(bias != nullptr && bias->default_value == 2.f && !bias_closed && bias_shown && !bias_without,
        "D14 Texture LOD Bias: Sharper by default, under More Options while an upscaler runs");
  // D18.
  const auto layered = Rows(&sliders, {.hud_layer = &sliders.hud_layer});
  const Setting* const hud_layer = find(layered, "FrameGenerationHudLayer");
  const Setting* const panels = find(layered, "FrameGenerationHudLayerOpacity");
  Check(hud_layer != nullptr && panels != nullptr && find(attila, "FrameGenerationHudLayer") == nullptr, "D18 the HUD layer's two rows, in a game that has it alone");
  if (hud_layer != nullptr && panels != nullptr) {
    sliders.method = 5.f;
    sliders.frame_generation = 1.f;
    bridge.shared = block.get();
    for (const auto& [backend, name, shown] : {std::tuple{bridge_api::FG_BACKEND_DLSS, "DLSS", true}, std::tuple{bridge_api::FG_BACKEND_FSR, "FSR", true},
                                               std::tuple{bridge_api::FG_BACKEND_XESS, "XeSS", false}}) {
      block->fg_running = backend;
      bool as_expected = hud_layer->is_visible() == shown && panels->is_visible() == shown;
      for (const float recomposition : {0.f, 1.f}) {
        for (const float layer : {0.f, 1.f}) {
          sliders.hud_recomposition = recomposition;
          sliders.hud_layer = layer;
          const bool can_be_set = recomposition != 0.f || backend == bridge_api::FG_BACKEND_FSR;
          as_expected = as_expected && (!shown || (hud_layer->is_enabled() == can_be_set && panels->is_enabled() == (can_be_set && layer != 0.f)));
        }
      }
      Check(as_expected, std::string("D18 the HUD layer's two rows with Frame Generation by ") + name);
    }
    sliders.frame_generation = 0.f;
    const bool without = hud_layer->is_visible() || panels->is_visible();
    Check(!without, "D18 no Frame Generation: neither row");
    sliders.hud_layer = 0.f;
    block->fg_running = bridge_api::FG_BACKEND_DLSS;
    bridge.shared = nullptr;
  }
  // D19.
  const auto with_shine = Rows(&sliders, {.rr_inputs = {ShineDetailRow()}});
  const Setting* const shine = find(with_shine, "RayReconstructionShineDetail");
  Check(shine != nullptr && shine->default_value == 0.f && shine->binding == &shine_detail_row && find(attila, "RayReconstructionShineDetail") == nullptr, "D19 Shine Detail: off by default, in a game that has it alone");
  if (shine != nullptr) {
    const auto shown = [&](float method, float reconstruction) {
      sliders.method = method;
      sliders.ray_reconstruction = reconstruction;
      return shine->is_visible();
    };
    const float chosen = sliders.ray_reconstruction;
    const bool with = shown(5.f, 1.f) && shown(5.f, 2.f);
    const bool without = shown(5.f, 0.f) || shown(6.f, 1.f) || shown(7.f, 1.f) || shown(4.f, 1.f);
    sliders.method = 5.f;
    sliders.ray_reconstruction = 1.f;
    draw_more_options(owned, false);
    const bool closed = !shine->is_visible();
    draw_more_options(owned, true);
    sliders.ray_reconstruction = chosen;
    Check(with && !without && closed, "D19 Shine Detail: shown while Ray Reconstruction is chosen, under More Options, and only then");
    Check(std::ranges::none_of(page::LEVEL_TABLES, [](const page::LevelTable& table) { return std::ranges::any_of(table.rows, [](const page::LevelRow& row) { return row.key == "RayReconstructionShineDetail"; }); }),
          "D19 Shine Detail: no level of RT/PT Quality sets it");
  }
  twattila::rt_scene::internal::scene_shaders = {};
  draw_more_options(owned, false);
  }
  // D16.
  {
    auto& refusal = bridge_api::bridge.dlss_refusal;
    const auto runs_fsr = [] { return feature::AaSettings({.method = 5.f}).method == aa::Method::FSR; };
    feature::game_render_scale.store(0.5f);
    const bool asked = !runs_fsr();
    refusal.refused = bridge_api::DLSS_REFUSED_FEATURE;
    const bool stays = runs_fsr() && runs_fsr();
    const bool names_the_card = lines("DLSS can't start") != 0;
    feature::game_render_scale.store(0.77f);
    const bool again = !runs_fsr() && refusal.refused == 0 && refusal.ask_again;
    refusal.ask_again = false;
    feature::game_render_scale.store(0.f);
    Check(asked && stays && again, "D16 DLSS refused at the game's own scale: FSR there, DLSS asked for again at another scale");
    Check(asked && stays && !names_the_card, "D16 a refused scale: no line that this card can not start DLSS");
  }
  // D17.
  {
    namespace anti_lag = twattila::anti_lag;
    const auto radeon = Rows(&sliders, {.anti_lag = &anti_lag::row});
    const Setting* const anti_lag_row = find(radeon, "AntiLag2");
    const Setting* const limit_row = find(radeon, "FrameGenerationFrameLimit");
    bridge_api::gpu_vendor = 0x1002;
    block->fg_running = bridge_api::FG_BACKEND_FSR;
    block->fg_failed = 0;
    bridge.shared = block.get();
    sliders.method = 6.f;
    const auto shown = [&](bool available, float row, float generation, uint32_t failed) {
      anti_lag::internal::available = available;
      anti_lag::row = row;
      sliders.frame_generation = generation;
      block->fg_failed = failed;
      return limit_row != nullptr && limit_row->is_visible();
    };
    Check(anti_lag_row != nullptr && find(attila, "AntiLag2") == nullptr && !shown(false, 1.f, 0.f, 0) && !anti_lag_row->is_visible()
              && shown(true, 1.f, 0.f, 0) && limit_row->is_enabled() && anti_lag_row->is_visible() && !shown(true, 0.f, 0.f, 0),
          "D17 Anti-Lag 2's row where the driver takes it, Frame Rate Limit with it");
    Check(anti_lag_row != nullptr && anti_lag_row->default_value == 0.f, "D17 Anti-Lag 2 off by default: no Radeon has played it yet");
    Check(!shown(true, 1.f, 1.f, 0), "D17 Frame Rate Limit hidden with FSR's Frame Generation chosen: nothing holds it in play");
    Check(shown(true, 1.f, 1.f, 1), "D17 Frame Rate Limit shown where Frame Generation failed");
    shown(false, -1.f, 0.f, 0);
    bridge.shared = nullptr;
  }
  std::printf(failures == 0 ? "DLSS ROWS: ALL PASSED\n" : "DLSS ROWS: %d FAILED\n", failures);
  return failures;
}
