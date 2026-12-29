// Output Auto's preset switch (twattila/output_encoding.hpp): a first start without Windows HDR takes the SDR preset, the
// Recommended preset once when Windows HDR comes on, the SDR preset again when it goes, and nothing after a row changed;
// a first start with Windows HDR on is never given a preset, nor one whose display query failed (SDR out, no SDR preset).
// Also the first start's key (tonemapper unless the game names its own), the D3D11 proxy's target beside each output, an
// addon that never configures the output (its own target stays), a game that owns its output chain (presets as Auto,
// the chain's target stays), the default HDR outputs (Auto HDR10, scRGB only where chosen: R-354, ATN 12-08) and Ryse's
// configuration (HDR10 with its frame generation or Auto, scRGB where chosen without it).
// Then Follow, the running chain's output (R-475), on a scripted Windows: each PASS line names its rows.
// Preset Off: Configure's SDR look and its rows at the game's own (preset_off_rows), also after a detach and attach, unless
// the add-on hands settings::Use its own; the graphics rows as they were. The same in every add-on's addon.cpp, read as text
// under <src root>: a look before Use, no graphics key in it (CONTROL: without the look, or with a graphics key, it is named).
// tests.exe [control | <src root>].
// A fake ReShade.ini, the real settings code, restarts between steps. `control`: the first start with Windows HDR on leaves no "off" mark; its sequence must then fail.
#define ImTextureID ImU64  // as the add-ons, before ReShade's header: ImGui through its function table (settings::Use's overlay)

#include <windows.h>
#include <deps/imgui/imgui.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <tuple>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../tw_device_loss/mock_reshade.hpp"
#include "src/games/twattila/output_encoding.hpp"

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "tw_output_encoding";

static std::map<std::pair<std::string, std::string>, std::string> ini;
static std::string last_log;

extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { last_log += std::string(message) + "\n"; }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char* section, const char* key, char* value, size_t* size) {
  const auto found = ini.find({section, key});
  if (found == ini.end()) return false;
  const size_t needed = found->second.size() + 1;
  if (value != nullptr && *size > 0) {
    const size_t copied = std::min(needed, *size) - 1;
    std::memcpy(value, found->second.data(), copied);
    value[copied] = '\0';
  }
  *size = needed;
  return true;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char* section, const char* key, const char* value) {
  ini[{section, key}] = value;
}
}

namespace output = twattila::output_encoding;
namespace settings = renodx::utils::settings;

static float shader_encoding = -1.f;
static float tonemapper = 0.f;
static float bloom = 0.f;
static float video_autohdr = 0.f;
static float peak = 0.f;
static float video_repair = 0.f;
static float traced_shadows = 0.f;
static int sdr_applied = 0;
static int recommended_applied = 0;

static settings::Settings rows = {
    new settings::Setting{.key = "tonemapper", .binding = &tonemapper, .value_type = settings::SettingValueType::INTEGER, .default_value = 1.f, .labels = {"SDR", "V30", "V31", "V35"}},
    new settings::Setting{.key = "bloom", .binding = &bloom, .default_value = 1.f, .max = 2.f},
    new settings::Setting{.key = "video_autohdr", .binding = &video_autohdr, .default_value = 0.f, .max = 1.f},
    new settings::Setting{.key = "peak", .binding = &peak, .default_value = 400.f, .max = 10000.f},
    new settings::Setting{.key = "video_repair", .binding = &video_repair, .default_value = 1.f, .max = 1.f},
    new settings::Setting{.key = "RayTracedSunShadows", .binding = &traced_shadows, .default_value = 0.f, .max = 1.f},
    new settings::Setting{.key = "SwapChainEncoding", .value_type = settings::SettingValueType::INTEGER, .default_value = 3.f, .labels = {"HDR10", "scRGB", "SDR", "Auto"}, .is_global = true},
};

static void SdrPreset() {
  ++sdr_applied;
  settings::UpdateSettings({{"tonemapper", 0.f}, {"bloom", 1.f}, {"video_autohdr", 0.f}});
}
static void RecommendedPreset() {
  ++recommended_applied;
  settings::UpdateSettings({{"tonemapper", 3.f}, {"bloom", 0.35f}, {"video_autohdr", 0.2f}});
}

static bool control = false;
constexpr output::WindowsHdr HDR_ON = {.known = true, .on = true};
constexpr output::WindowsHdr HDR_OFF = {.known = true, .on = false};
constexpr output::WindowsHdr NO_ANSWER = {.known = false, .on = true};  // no display path for the window (WindowsHdr's default)
// The display's advanced-colour query failed (Decide(HWND)'s hdr_of): the output falls to SDR, the look must not.
constexpr output::WindowsHdr QUERY_FAILED = {.known = false, .on = false};

// A game start: the addon loads its rows from the ini (settings::Use's order) and configures the output.
static void Start(int output_setting = output::AUTO, const char* first_start_key = output::Config{}.first_start_key,
                  bool game_owned_output = false, const char* peak_key = output::Config{}.peak_key) {
  output::decided = std::nullopt;
  output::first_start = false;
  for (auto* row : rows) row->Set(row->default_value);
  settings::LoadGlobalSettings();
  settings::LoadSettings(settings::global_name + "-preset1");
  output::Configure({
      .shader_encoding = &shader_encoding,
      .setting = output_setting,
      .first_start_without_hdr = &SdrPreset,
      .first_start_key = first_start_key,
      .recommended_preset = &RecommendedPreset,
      .game_owned_output = game_owned_output,
      .peak_key = peak_key,
      .preset_off_rows = {{"video_repair", 0.f}},
  });
}

// What a D3D9 game's D3D11 proxy would present (utils::device_proxy's target, beside the swapchain mod's).
static bool ProxyTarget(reshade::api::format format, reshade::api::color_space color_space) {
  return renodx::utils::device_proxy::target_format == format && renodx::utils::device_proxy::target_color_space == color_space
         && renodx::mods::swapchain::target_format == format && renodx::mods::swapchain::target_color_space == color_space;
}

static void Fresh() {
  ini.clear();
  sdr_applied = 0;
  recommended_applied = 0;
  last_log.clear();
}

static std::string State() { return settings::ReadGlobalString(output::PRESET_SWITCH_KEY); }

static std::string Saved(const char* key) {
  const auto found = ini.find({settings::global_name + "-preset1", key});
  return (found == ini.end()) ? std::string("none") : found->second;
}

// The player moves a row on the page: the overlay saves every row of the preset at once.
static void PlayerSets(const char* key, float value) {
  settings::UpdateSetting(key, value);
  settings::SaveSettings(settings::global_name + "-preset1");
}

static int SdrFirstStart() {
  Fresh();
  Start();
  CHECK(output::first_start);
  output::Decide(HDR_OFF);
  CHECK(shader_encoding == static_cast<float>(output::SDR));
  CHECK(ProxyTarget(reshade::api::format::r10g10b10a2_unorm, reshade::api::color_space::srgb_nonlinear));
  CHECK(sdr_applied == 1 && recommended_applied == 0);
  CHECK(tonemapper == 0.f && Saved("tonemapper") == "0");
  CHECK(State().starts_with("sdr "));
  CHECK(last_log.find("the SDR preset applied") != std::string::npos);
  // A new swap chain in the same session, still without HDR: nothing.
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 1);

  Start();
  CHECK(!output::first_start);
  output::Decide(HDR_ON);
  CHECK(shader_encoding == static_cast<float>(output::HDR10));
  CHECK(ProxyTarget(reshade::api::format::r10g10b10a2_unorm, reshade::api::color_space::hdr10_st2084));
  CHECK(recommended_applied == 1 && sdr_applied == 1);
  CHECK(tonemapper == 3.f && Saved("tonemapper") == "3" && Saved("bloom") == "0.35");
  CHECK(State().starts_with("hdr "));
  CHECK(last_log.find("the HDR preset applied") != std::string::npos);

  Start();
  output::Decide(HDR_ON);
  output::Decide(HDR_ON);
  CHECK(recommended_applied == 1 && sdr_applied == 1 && tonemapper == 3.f);
  // No answer from Windows: the output stays, and so does the look.
  output::Decide(NO_ANSWER);
  CHECK(recommended_applied == 1 && sdr_applied == 1);

  Start();
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 2 && recommended_applied == 1 && tonemapper == 0.f && Saved("tonemapper") == "0");
  CHECK(State().starts_with("sdr "));

  Start();
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 2 && recommended_applied == 1);
  // Windows HDR on within a session (a display change rebuilds the swap chain): the switch too.
  output::Decide(HDR_ON);
  CHECK(recommended_applied == 2 && tonemapper == 3.f);
  std::printf("PASS SDR first start -> HDR (Recommended once) -> HDR again (nothing) -> SDR (SDR preset) -> SDR (nothing)\n");
  return 0;
}

static int HdrFirstStart() {
  Fresh();
  Start();
  output::Decide(HDR_ON);
  CHECK(sdr_applied == 0 && recommended_applied == 0);
  CHECK(State() == "off");
  CHECK(Saved("tonemapper") == "none");
  if (control) ini.erase({settings::global_name, output::PRESET_SWITCH_KEY});

  Start();
  CHECK(output::first_start);  // still nothing saved
  output::Decide(HDR_OFF);
  CHECK(shader_encoding == static_cast<float>(output::SDR));
  CHECK(sdr_applied == 0 && recommended_applied == 0 && tonemapper == 1.f);

  Start();
  output::Decide(HDR_ON);
  CHECK(sdr_applied == 0 && recommended_applied == 0 && tonemapper == 1.f);
  CHECK(State() == "off");
  std::printf("PASS HDR first start -> SDR -> HDR (never a preset)\n");
  return 0;
}

static int PlayerChanged() {
  Fresh();
  Start();
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 1);
  PlayerSets("bloom", 0.5f);

  Start();
  output::Decide(HDR_ON);
  CHECK(recommended_applied == 0 && sdr_applied == 1 && bloom == 0.5f && tonemapper == 0.f);
  CHECK(State() == "off");
  CHECK(last_log.find("no automatic preset again") != std::string::npos);

  // Back to the preset's value: the key stays cleared.
  PlayerSets("bloom", 1.f);
  Start();
  output::Decide(HDR_OFF);
  Start();
  output::Decide(HDR_ON);
  CHECK(recommended_applied == 0 && sdr_applied == 1);
  std::printf("PASS SDR first start -> player changes a row -> HDR (nothing, key cleared for good)\n");

  // The change after the Recommended preset ends it too.
  Fresh();
  Start();
  output::Decide(HDR_OFF);
  Start();
  output::Decide(HDR_ON);
  CHECK(recommended_applied == 1);
  PlayerSets("video_autohdr", 0.5f);
  Start();
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 1 && video_autohdr == 0.5f && State() == "off");
  std::printf("PASS SDR first start -> HDR (Recommended) -> player changes a row -> SDR (nothing)\n");
  return 0;
}

// A game whose Peak row follows the display (peak_key): the followed value is no change of the player's, Auto still switches;
// another row's change ends the switch as before. The same steps without the key: the followed Peak ends it.
static int PeakFollowsDisplay() {
  for (const bool named : {true, false}) {
    for (const bool player_changed : {false, true}) {
      Fresh();
      const char* peak_key = named ? "peak" : "";
      Start(output::AUTO, "tonemapper", false, peak_key);
      output::Decide(HDR_OFF);
      CHECK(sdr_applied == 1 && Saved("peak") == "400" && State().starts_with("sdr "));
      if (player_changed) {
        PlayerSets("bloom", 0.5f);
      }
      settings::UpdateSetting("peak", 1000.f);
      output::Decide(HDR_ON);
      const bool switched = named && !player_changed;
      CHECK(recommended_applied == (switched ? 1 : 0) && State().starts_with(switched ? "hdr " : "off"));
      CHECK(peak == 1000.f);
      // The next start on another display.
      Start(output::AUTO, "tonemapper", false, peak_key);
      settings::UpdateSetting("peak", 600.f);
      output::Decide(HDR_OFF);
      CHECK(sdr_applied == (switched ? 2 : 1) && peak == 600.f);
    }
  }
  std::printf("PASS a Peak that follows the display is no changed row (peak_key); without the key it ends Auto's switch\n");
  return 0;
}

// An update of the add-on between two starts (12-25, OLD51 S2): a row it brings, one it no longer has: no change of the player's, Auto still
// switches; a row the player changed ends it as before. And the state add-ons before 12-25 wrote (a hash of every row) counts once more.
static int NewerAddon() {
  float added = 0.f;
  settings::Setting row = {.key = "new_row", .binding = &added, .default_value = 0.5f, .max = 1.f};
  const settings::Settings shipped = rows;
  for (const bool player_changed : {false, true}) {
    Fresh();
    rows = shipped;
    Start();
    output::Decide(HDR_OFF);
    CHECK(sdr_applied == 1 && State() == "sdr rows");
    if (player_changed) {
      PlayerSets("bloom", 0.5f);
    }
    rows.push_back(&row);
    Start();
    CHECK(added == 0.5f);
    output::Decide(HDR_ON);
    CHECK(recommended_applied == (player_changed ? 0 : 1) && State() == (player_changed ? "off" : "hdr rows"));
    if (player_changed) continue;
    // Its row moved after that preset, which kept it: a change; gone with the next add-on: none.
    rows = shipped;
    std::erase_if(rows, [](const settings::Setting* setting) { return setting->key == "video_autohdr"; });
    Start();
    output::Decide(HDR_OFF);
    CHECK(sdr_applied == 2 && State() == "sdr rows");
  }
  // The player changes the brought row itself, at a later start than its first: a change too.
  Fresh();
  rows = shipped;
  Start();
  output::Decide(HDR_OFF);
  rows.push_back(&row);
  Start();
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 1 && State() == "sdr rows");
  PlayerSets("new_row", 0.9f);
  Start();
  CHECK(added == 0.9f);
  output::Decide(HDR_ON);
  CHECK(recommended_applied == 0 && State() == "off");
  rows = shipped;
  for (const bool player_changed : {false, true}) {
    Fresh();
    Start();
    output::Decide(HDR_OFF);
    // That add-on's file: "sdr <FNV-1a of each row's key with its 0 and its value>", no kept rows.
    uint32_t hash = 2166136261u;
    for (const auto* setting : rows) {
      if (setting->is_global || setting->key == output::Config{}.peak_key) continue;
      const float value = setting->GetValue();
      std::string bytes = setting->key + '\0';
      bytes.append(reinterpret_cast<const char*>(&value), sizeof(value));
      for (const char byte : bytes) hash = (hash ^ static_cast<uint8_t>(byte)) * 16777619u;
    }
    std::erase_if(ini, [](const auto& entry) { return entry.first.first == settings::global_name + output::PRESET_ROWS_SECTION; });
    char state[16];
    std::snprintf(state, sizeof(state), "sdr %08x", hash);
    settings::WriteGlobalString(output::PRESET_SWITCH_KEY, state);
    if (player_changed) {
      PlayerSets("bloom", 0.5f);
    }
    Start();
    output::Decide(HDR_OFF);
    CHECK(sdr_applied == 1 && State() == (player_changed ? "off" : "sdr rows"));
    Start();
    output::Decide(HDR_ON);
    CHECK(recommended_applied == (player_changed ? 0 : 1));
  }
  std::printf("PASS an update that adds or drops a row does not end Auto's switch; the state before 12-25 counts once more\n");
  return 0;
}

static int OtherStarts() {
  // A player with saved rows from before (no key): never a preset.
  Fresh();
  ini[{settings::global_name + "-preset1", "tonemapper"}] = "2";
  Start();
  output::Decide(HDR_OFF);
  Start();
  output::Decide(HDR_ON);
  CHECK(sdr_applied == 0 && recommended_applied == 0 && tonemapper == 2.f && State().empty());

  // Output SDR or HDR10 chosen: no preset, at a first start either.
  Fresh();
  ini[{settings::global_name, "SwapChainEncoding"}] = "2";
  Start(output::SDR);
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 0 && State().empty());
  Start(output::HDR10);
  output::Decide(HDR_ON);
  CHECK(recommended_applied == 0 && State().empty());
  CHECK(ProxyTarget(reshade::api::format::r10g10b10a2_unorm, reshade::api::color_space::hdr10_st2084));

  // Windows gave no answer at the first start (HDR assumed): no decision yet, the next first start decides.
  Fresh();
  Start();
  output::Decide(NO_ANSWER);
  CHECK(sdr_applied == 0 && State().empty());
  Start();
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 1 && State().starts_with("sdr "));

  // The query failed at the first start (an HDR display: remote session, driver start): SDR out for that chain, but no
  // SDR preset and no decision; the next first start with Windows HDR on is never given one.
  Fresh();
  Start();
  output::Decide(QUERY_FAILED);
  CHECK(shader_encoding == static_cast<float>(output::SDR));
  CHECK(sdr_applied == 0 && recommended_applied == 0 && State().empty() && Saved("tonemapper") == "none");
  Start();
  CHECK(output::first_start);
  output::Decide(HDR_ON);
  CHECK(sdr_applied == 0 && recommended_applied == 0 && State() == "off");

  // A player who switched Output to SDR after the SDR first start: no switch while it is not Auto, the key stays.
  Fresh();
  Start();
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 1 && State().starts_with("sdr "));
  Start(output::SDR);
  output::Decide(HDR_ON);
  CHECK(recommended_applied == 0 && State().starts_with("sdr "));
  std::printf("PASS saved rows before, chosen Output, no answer and a failed query at the first start\n");
  return 0;
}

static int FirstStartKeys() {
  // The default key stays the Total War add-ons' tonemapper: another add-on's Rendering Mode row is no saved look.
  Fresh();
  ini[{settings::global_name + "-preset1", "rendering_mode"}] = "3";
  Start();
  CHECK(output::first_start);
  ini[{settings::global_name + "-preset1", "tonemapper"}] = "2";
  Start();
  CHECK(!output::first_start);

  // A game whose Rendering Mode row has its own key (R.U.S.E.'s rendering_mode): only that row's saved value counts.
  Fresh();
  ini[{settings::global_name + "-preset1", "tonemapper"}] = "2";
  Start(output::AUTO, "rendering_mode");
  CHECK(output::first_start);
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 1 && State().starts_with("sdr "));

  Fresh();
  ini[{settings::global_name + "-preset1", "rendering_mode"}] = "3";
  Start(output::AUTO, "rendering_mode");
  CHECK(!output::first_start);
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 0 && recommended_applied == 0 && State().empty());
  std::printf("PASS first-start key: tonemapper by default, a game's own key (rendering_mode)\n");
  return 0;
}

static int NotConfigured() {
  // An addon that never configures the output (Divinity 2 with device_loss): a new chain's Decide and a fallback chain's
  // Apply(SDR) leave the addon's HDR10 target. The same calls on a configured output change it (the check sees a change).
  Fresh();
  Start(output::HDR10);
  output::Decide(HDR_OFF);
  CHECK(renodx::mods::swapchain::target_color_space == reshade::api::color_space::srgb_nonlinear);
  output::config = {};
  output::decided = std::nullopt;
  renodx::mods::swapchain::SetUseHDR10(true);
  last_log.clear();
  output::Decide(HDR_OFF);
  output::Apply(output::SDR);
  CHECK(renodx::mods::swapchain::target_format == reshade::api::format::r10g10b10a2_unorm);
  CHECK(renodx::mods::swapchain::target_color_space == reshade::api::color_space::hdr10_st2084);
  CHECK(!output::decided.load().has_value() && last_log.empty());
  std::printf("PASS not configured: Decide and Apply leave the addon's own output\n");
  return 0;
}

static int GameOwnedOutput() {
  // A game that makes its own HDR10 chain (Divinity 2): the first start without Windows HDR still takes the SDR preset and
  // Auto's switch, the shaders get each output, but the swap chain's and the proxy's target stay the addon's HDR10. The
  // same start without the flag changes them (the check sees a change).
  Fresh();
  renodx::mods::swapchain::SetUseHDR10(true);
  renodx::utils::device_proxy::SetTargetFormat(reshade::api::format::r10g10b10a2_unorm);
  renodx::utils::device_proxy::SetTargetColorSpace(reshade::api::color_space::hdr10_st2084);
  Start(output::AUTO, "rendering_mode", true);
  CHECK(output::first_start);
  output::Decide(HDR_OFF);
  CHECK(shader_encoding == static_cast<float>(output::SDR));
  CHECK(sdr_applied == 1 && State().starts_with("sdr "));
  CHECK(ProxyTarget(reshade::api::format::r10g10b10a2_unorm, reshade::api::color_space::hdr10_st2084));
  Start(output::AUTO, "rendering_mode", true);
  output::Decide(HDR_ON);
  CHECK(recommended_applied == 1 && State().starts_with("hdr "));
  CHECK(ProxyTarget(reshade::api::format::r10g10b10a2_unorm, reshade::api::color_space::hdr10_st2084));

  Fresh();
  Start(output::AUTO, "rendering_mode", false);
  output::Decide(HDR_OFF);
  CHECK(sdr_applied == 1 && ProxyTarget(reshade::api::format::r10g10b10a2_unorm, reshade::api::color_space::srgb_nonlinear));
  std::printf("PASS game-owned output: presets and shader output as Auto, the chain's target left alone\n");
  return 0;
}

static int DefaultHdr() {
  // The default HDR outputs (no hdr_encoding: every game but Ryse and Shogun 2): Auto's is HDR10, scRGB only where chosen,
  // HDR10 where chosen.
  Fresh();
  ini[{settings::global_name + "-preset1", "tonemapper"}] = "3";  // saved rows: no first start
  Start(output::AUTO);
  output::Decide(HDR_ON);
  CHECK(shader_encoding == static_cast<float>(output::HDR10));
  CHECK(ProxyTarget(reshade::api::format::r10g10b10a2_unorm, reshade::api::color_space::hdr10_st2084));
  CHECK(last_log.find("Output: HDR10 (Windows HDR on).") != std::string::npos);
  Start(output::SCRGB);
  output::Decide(HDR_ON);
  CHECK(shader_encoding == static_cast<float>(output::SCRGB));
  CHECK(ProxyTarget(reshade::api::format::r16g16b16a16_float, reshade::api::color_space::extended_srgb_linear));
  Start(output::HDR10);
  output::Decide(HDR_ON);
  CHECK(shader_encoding == static_cast<float>(output::HDR10));
  CHECK(ProxyTarget(reshade::api::format::r10g10b10a2_unorm, reshade::api::color_space::hdr10_st2084));
  CHECK(sdr_applied == 0 && recommended_applied == 0);
  std::printf("PASS default HDR: Auto HDR10, scRGB only where chosen\n");
  return 0;
}

static int RyseConfig() {
  // Ryse's configuration (rysesonofrome/addon.cpp's Configure): its hdr_encoding takes HDR10 when its frame generation is on
  // ("Ryse AA" FrameGeneration: no scRGB there) and for Auto, scRGB only where chosen without it; Windows HDR off is SDR
  // either way; its log prefix.
  const auto start_ryse = [](int output_setting) {
    output::decided = std::nullopt;
    output::first_start = false;
    for (auto* row : rows) row->Set(row->default_value);
    settings::LoadGlobalSettings();
    settings::LoadSettings(settings::global_name + "-preset1");
    output::Configure({
        .shader_encoding = &shader_encoding,
        .setting = output_setting,
        .hdr_encoding = [](int setting) {
          bool frame_generation = false;
          reshade::get_config_value(nullptr, "Ryse AA", "FrameGeneration", frame_generation);
          return (setting == output::SCRGB && !frame_generation) ? output::SCRGB : output::HDR10;
        },
        .first_start_without_hdr = &SdrPreset,
        .recommended_preset = &RecommendedPreset,
        .log_name = "[Ryse]",
    });
  };
  Fresh();
  ini[{settings::global_name + "-preset1", "tonemapper"}] = "3";  // saved rows: no first start
  start_ryse(output::AUTO);
  output::Decide(HDR_ON);
  CHECK(shader_encoding == static_cast<float>(output::HDR10));
  CHECK(ProxyTarget(reshade::api::format::r10g10b10a2_unorm, reshade::api::color_space::hdr10_st2084));
  CHECK(last_log.find("[Ryse] Output: HDR10 (Windows HDR on).") != std::string::npos);
  ini[{"Ryse AA", "FrameGeneration"}] = "1";
  start_ryse(output::AUTO);
  output::Decide(HDR_ON);
  CHECK(shader_encoding == static_cast<float>(output::HDR10));
  CHECK(ProxyTarget(reshade::api::format::r10g10b10a2_unorm, reshade::api::color_space::hdr10_st2084));
  start_ryse(output::SCRGB);
  output::Decide(HDR_ON);
  CHECK(shader_encoding == static_cast<float>(output::HDR10));
  start_ryse(output::AUTO);
  output::Decide(HDR_OFF);
  CHECK(shader_encoding == static_cast<float>(output::SDR));
  CHECK(ProxyTarget(reshade::api::format::r10g10b10a2_unorm, reshade::api::color_space::srgb_nonlinear));
  CHECK(sdr_applied == 0 && recommended_applied == 0);
  ini.erase({"Ryse AA", "FrameGeneration"});
  start_ryse(output::SCRGB);
  output::Decide(HDR_ON);
  CHECK(shader_encoding == static_cast<float>(output::SCRGB));
  CHECK(ProxyTarget(reshade::api::format::r16g16b16a16_float, reshade::api::color_space::extended_srgb_linear));
  std::printf("PASS Ryse: frame generation takes HDR10, Auto's HDR HDR10, scRGB where chosen without it, SDR without Windows HDR, [Ryse] lines\n");
  return 0;
}

// Follow: the game's running chain against a scripted Windows. The rows are R-475's table (T1).
constexpr uint64_t FRAME_US = 8333;  // 120 fps
static HMONITOR const FIRST_MONITOR = reinterpret_cast<HMONITOR>(static_cast<uintptr_t>(1));
static HMONITOR const SECOND_MONITOR = reinterpret_cast<HMONITOR>(static_cast<uintptr_t>(2));

constexpr auto HDR10_SPACE = reshade::api::color_space::hdr10_st2084;
constexpr auto SCRGB_SPACE = reshade::api::color_space::extended_srgb_linear;
constexpr auto SDR_SPACE = reshade::api::color_space::srgb_nonlinear;

struct World {
  uint64_t now_us = 0;
  std::map<HMONITOR, bool> hdr = {{FIRST_MONITOR, true}, {SECOND_MONITOR, true}};
  std::map<HMONITOR, float> peak = {{FIRST_MONITOR, 1000.f}, {SECOND_MONITOR, 600.f}};
  HMONITOR monitor = FIRST_MONITOR;
  bool minimised = false;
  std::set<HWND> windows;           // that exist
  bool answers = true;              // the window's display is found
  bool makes_factory = true;
  bool factory_ever_current = true;
  bool flips = false;               // each question answers the opposite of the one before
  uint64_t displays = 1;            // counts the changes
  std::optional<uint64_t> factory;  // the kept factory's
  int questions = 0;
  bool accepts = true;              // SetColorSpace1
  bool lists = true;                // CheckColorSpaceSupport
  std::vector<reshade::api::color_space> color_spaces;  // accepted, in order
  int refused = 0;

  std::map<HMONITOR, uint32_t> bits;  // a colour; 0 (none named): Windows does not say
  void SetHdr(bool on) {
    hdr[monitor] = on;
    ++displays;
  }
};
static World world;
static float sdr_linear_output = 0.f;
static float sdr_dither = 0.f;
static float shown_peak = 0.f;

static output::WindowsHdr Ask(HWND, Microsoft::WRL::ComPtr<IDXGIFactory1>*) {
  ++world.questions;
  world.factory.reset();
  if (!world.makes_factory) return {.known = false, .on = false};
  world.factory = world.displays;
  if (!world.answers) return {.known = false, .on = false};
  if (world.flips) {
    world.hdr[world.monitor] = !world.hdr[world.monitor];
  }
  const bool on = world.hdr[world.monitor];
  return {.known = true, .on = on, .on_elsewhere = !on && (world.hdr[FIRST_MONITOR] || world.hdr[SECOND_MONITOR]), .peak_nits = world.peak[world.monitor],
          .bits_per_color = world.bits[world.monitor]};
}

struct ChainDevice : mock::Device {
  std::map<uint64_t, uint64_t> data;  // by the GUID's first half
  reshade::api::device_api api = reshade::api::device_api::d3d11;
  static uint64_t Key(const uint8_t guid[16]) {
    uint64_t key = 0;
    std::memcpy(&key, guid, sizeof(key));
    return key;
  }
  reshade::api::device_api get_api() const override { return api; }
  void get_private_data(const uint8_t guid[16], uint64_t* value) const override {
    const auto found = data.find(Key(guid));
    *value = (found == data.end() ? 0 : found->second);
  }
  void set_private_data(const uint8_t guid[16], const uint64_t value) override { data[Key(guid)] = value; }
  reshade::api::resource_desc get_resource_desc(reshade::api::resource buffer) const override {
    return {3840, 2160, 1, 1, static_cast<reshade::api::format>(buffer.handle), 1, reshade::api::memory_heap::gpu_only, reshade::api::resource_usage::render_target};
  }
};

struct Chain : mock::Swapchain {
  ChainDevice chain_device;
  void* window = nullptr;
  reshade::api::color_space color_space = SDR_SPACE;  // its own: what SetColorSpace1 took
  reshade::api::format format = reshade::api::format::unknown;
  reshade::api::device* get_device() override { return &chain_device; }
  void* get_hwnd() const override { return window; }
  reshade::api::color_space get_color_space() const override { return color_space; }
  reshade::api::resource get_back_buffer(uint32_t) override { return {static_cast<uint64_t>(format)}; }
  bool check_color_space_support(reshade::api::color_space) const override { return world.lists; }
};

// A chain is destroyed: ReShade's event, then the mod's own list.
static void Destroy(Chain* chain) {
  output::OnDestroySwapchain(chain, false);
  if (auto* mod_data = renodx::utils::data::Get<renodx::mods::swapchain::DeviceData>(&chain->chain_device); mod_data != nullptr) {
    mod_data->upgraded_swapchains.erase(chain);
  }
}

// A chain is made, in the add-on's order: the output decided (device_loss.hpp BeforeSwapchainMod: D3D11's), the mod's
// upgrade, both init_swapchain events; the mod ignores a refused colour space.
static void Make(Chain* chain, bool upgraded = true, reshade::api::format format = reshade::api::format::unknown) {
  if (chain->chain_device.api == reshade::api::device_api::d3d11) {
    output::Decide(HWND{});
  }
  chain->format = (format == reshade::api::format::unknown) ? renodx::mods::swapchain::target_format : format;
  if (upgraded) {
    renodx::mods::swapchain::upgraded_swapchain_desc = reshade::api::swapchain_desc{};
  } else {
    renodx::mods::swapchain::upgraded_swapchain_desc.reset();
  }
  output::OnInitSwapchain(chain);
  chain->color_space = (chain->format == reshade::api::format::r16g16b16a16_float ? SCRGB_SPACE : SDR_SPACE);  // DXGI's
  if (upgraded && world.accepts) {
    chain->color_space = renodx::mods::swapchain::target_color_space;
  }
  renodx::mods::swapchain::DeviceData* mod_data = nullptr;
  renodx::utils::data::CreateOrGet(&chain->chain_device, mod_data);
  if (upgraded) {
    mod_data->upgraded_swapchains[chain] = {};
  }
  renodx::mods::swapchain::upgraded_swapchain_desc.reset();
}

static void Present(Chain* chain, double seconds = 0.) {
  const uint64_t end_us = world.now_us + static_cast<uint64_t>(seconds * 1e6);
  do {
    world.now_us += FRAME_US;
    output::Follow(chain);
  } while (world.now_us < end_us);
}

// A game start with Follow on.
static void StartFollowing(int output_setting) {
  world = {};
  output::Uninstall();
  output::answers_settled = false;
  sdr_linear_output = 0.f;
  shown_peak = 0.f;
  Start(output_setting);
  output::config.follow_display = true;
  output::config.sdr_linear_output = &sdr_linear_output;
  output::config.sdr_dither = &sdr_dither;
  output::config.display_peak = [](float nits) { shown_peak = nits; };
  output::follow_calls = {
      .now_ms = [] { return world.now_us / 1000; },
      .monitor = [](HWND) { return world.monitor; },
      .minimised = [](HWND) { return world.minimised; },
      .window_exists = [](HWND window) { return world.windows.contains(window); },
      .factory_current = [] { return world.factory == world.displays && world.factory_ever_current; },
      .display_hdr = &Ask,
      .change_color_space = [](reshade::api::swapchain* swapchain, reshade::api::color_space color_space) {
        if (!world.accepts) {
          ++world.refused;
          return false;
        }
        world.color_spaces.push_back(color_space);
        static_cast<Chain*>(swapchain)->color_space = color_space;
        return true;
      },
  };
}

// The whole output at once: the shader's encoding, the chain's colour space (a resize's too), the linear flag, `decided`.
static bool Shows(int encoding, reshade::api::color_space color_space, bool linear = false) {
  const bool shown = shader_encoding == static_cast<float>(encoding) && renodx::mods::swapchain::target_color_space == color_space
                     && (world.color_spaces.empty() || world.color_spaces.back() == color_space) && sdr_linear_output == (linear ? 1.f : 0.f)
                     && output::decided.load() == encoding;
  if (!shown) {
    std::printf("  output %g, colour space %d (last set %d), linear %g, decided %d\n", shader_encoding,
                static_cast<int>(renodx::mods::swapchain::target_color_space),
                world.color_spaces.empty() ? -1 : static_cast<int>(world.color_spaces.back()), sdr_linear_output, output::decided.load().value_or(-1));
  }
  return shown;
}

// 1, 2, 10: Windows HDR on, off and on again, on each chain and setting.
static int FollowSwitch() {
  for (const int setting : {output::AUTO, output::HDR10, output::SCRGB, output::SDR}) {
    Fresh();
    StartFollowing(setting);
    Chain chain;
    Make(&chain);
    const bool float_chain = setting == output::SCRGB;
    const int hdr = (setting == output::SDR) ? output::SDR : (float_chain ? output::SCRGB : output::HDR10);
    const auto hdr_space = (setting == output::SDR) ? SDR_SPACE : (float_chain ? SCRGB_SPACE : HDR10_SPACE);
    CHECK(chain.format == (float_chain ? reshade::api::format::r16g16b16a16_float : reshade::api::format::r10g10b10a2_unorm));
    const auto kept_format = renodx::mods::swapchain::target_format;
    Present(&chain, 2.);
    CHECK(Shows(hdr, hdr_space) && world.questions == 3 && !output::following.pending && shown_peak == 1000.f);
    CHECK(world.color_spaces.empty());
    for (int round = 0; round < 2; ++round) {
      world.SetHdr(false);
      Present(&chain);  // the present that sees the change
      CHECK(Shows(output::SDR, float_chain ? SCRGB_SPACE : SDR_SPACE, float_chain));
      Present(&chain, 2.);
      CHECK(!output::following.pending);
      world.peak[FIRST_MONITOR] = 1500.f + static_cast<float>(round);
      world.SetHdr(true);
      Present(&chain);
      CHECK(Shows(hdr, hdr_space));
      Present(&chain, 2.);
      CHECK(!output::following.pending && shown_peak == 1500.f + static_cast<float>(round));
    }
    CHECK(renodx::mods::swapchain::target_format == kept_format);
    CHECK(world.color_spaces.size() == ((setting == output::SDR || float_chain) ? 0u : 4u));
    CHECK(sdr_applied == 0 && recommended_applied == 0);

    // 2: Windows HDR goes between the chain's Decide and its first present.
    Destroy(&chain);
    Chain second;
    Make(&second);
    world.SetHdr(false);
    Present(&second);
    CHECK(Shows(output::SDR, float_chain ? SCRGB_SPACE : SDR_SPACE, float_chain));
    // The old chain is not followed any more.
    world.SetHdr(true);
    const int questions = world.questions;
    Present(&chain, 2.);
    CHECK(world.questions == questions && shader_encoding == static_cast<float>(output::SDR));
    // A resize keeps the output and the flag.
    world.SetHdr(false);
    Present(&second, 2.);
    output::OnDestroySwapchain(&second, true);
    output::OnInitSwapchain(&second);
    CHECK(Shows(output::SDR, float_chain ? SCRGB_SPACE : SDR_SPACE, float_chain));

    // 10: the next chain is made for SDR (no display has HDR on), 10-bit: no linear flag from the float one.
    Destroy(&second);
    world.hdr[SECOND_MONITOR] = false;
    Chain third;
    Make(&third);
    CHECK(third.format == reshade::api::format::r10g10b10a2_unorm);
    CHECK(sdr_linear_output == 0.f && shader_encoding == static_cast<float>(output::SDR));
    world.color_spaces.clear();
    Present(&third, 2.);
    CHECK(Shows(output::SDR, SDR_SPACE));
    // 12: the window's last chain still lived, so the next is the game's own 8-bit one: no linear flag there either.
    if (float_chain) {
      Destroy(&third);
      world.SetHdr(true);
      Chain float_again;
      Make(&float_again);
      Present(&float_again, 2.);
      world.SetHdr(false);
      Present(&float_again, 2.);
      CHECK(Shows(output::SDR, SCRGB_SPACE, true));
      Destroy(&float_again);
      Chain fallback;
      Make(&fallback, false, reshade::api::format::r8g8b8a8_unorm);
      Present(&fallback, 2.);
      CHECK(shader_encoding == static_cast<float>(output::SDR) && sdr_linear_output == 0.f);
      Destroy(&fallback);
      Make(&third);
      Present(&third, 2.);
    }
    // A chosen scRGB made without Windows HDR: HDR10 on that chain when it comes (Microsoft's rule by the format).
    world.SetHdr(true);
    Present(&third);
    CHECK(Shows(setting == output::SDR ? output::SDR : output::HDR10, setting == output::SDR ? SDR_SPACE : HDR10_SPACE));
  }
  std::printf("PASS follow: Windows HDR on / off / on, a change before the first present, a resize, the next chain\n");
  return 0;
}

// 3: HDR off on the window's display and on for another: a new chain keeps a chosen HDR output, the shown one does not.
// Then the window goes to the display with HDR.
static int FollowDisplays() {
  for (const int setting : {output::HDR10, output::SCRGB}) {
    Fresh();
    StartFollowing(setting);
    world.hdr[FIRST_MONITOR] = false;
    Chain chain;
    Make(&chain);
    CHECK(shader_encoding == static_cast<float>(setting));
    Present(&chain);
    const bool float_chain = setting == output::SCRGB;
    CHECK(Shows(output::SDR, float_chain ? SCRGB_SPACE : SDR_SPACE, float_chain));
    Present(&chain, 2.);
    CHECK(!output::following.pending && shown_peak == 0.f);
    world.monitor = SECOND_MONITOR;
    Present(&chain);
    CHECK(Shows(setting, float_chain ? SCRGB_SPACE : HDR10_SPACE));
    Present(&chain, 2.);
    CHECK(!output::following.pending && shown_peak == 600.f);
  }
  std::printf("PASS follow: another display's HDR counts for a new chain only, and the window's move\n");
  return 0;
}

// 4: no answer. The first chain: SDR for Auto, HDR for a chosen HDR output; a running one: nothing changes.
static int FollowNoAnswer() {
  for (const int setting : {output::AUTO, output::HDR10, output::SCRGB, output::SDR}) {
    Fresh();
    StartFollowing(setting);
    world.answers = false;
    Chain first;
    Make(&first);
    const bool sdr = setting == output::AUTO || setting == output::SDR;
    CHECK(shader_encoding == static_cast<float>(sdr ? output::SDR : setting) && State().empty() && sdr_applied == 0);
    for (const bool from_hdr : {true, false}) {
      Fresh();
      StartFollowing(setting);
      world.hdr[FIRST_MONITOR] = from_hdr;
      world.hdr[SECOND_MONITOR] = false;
      Chain chain;
      Make(&chain);
      Present(&chain, 2.);
      const auto kept_ini = ini;
      const auto kept_encoding = shader_encoding;
      const auto kept_decided = output::decided.load();
      const auto kept_space = renodx::mods::swapchain::target_color_space;
      world.answers = false;
      world.SetHdr(!from_hdr);
      Present(&chain, 3.);
      CHECK(shader_encoding == kept_encoding && output::decided.load() == kept_decided && renodx::mods::swapchain::target_color_space == kept_space);
      CHECK(ini == kept_ini && output::following.pending);
    }
  }
  std::printf("PASS follow: no answer changes nothing\n");
  return 0;
}

// 5: the colour space refused. By SetColorSpace1, whatever the check lists; by the check alone only without Windows HDR.
static int FollowRefused() {
  for (const bool lists : {true, false}) {
    for (const bool to_hdr : {true, false}) {
      Fresh();
      StartFollowing(output::AUTO);
      world.hdr[FIRST_MONITOR] = !to_hdr;
      world.hdr[SECOND_MONITOR] = false;
      Chain chain;
      Make(&chain);
      Present(&chain, 2.);
      CHECK(!output::following.pending);
      const auto kept_ini = ini;
      last_log.clear();
      world.accepts = false;
      world.lists = lists;
      world.SetHdr(to_hdr);
      Present(&chain, 3.);
      CHECK(Shows(to_hdr ? output::SDR : output::HDR10, to_hdr ? SDR_SPACE : HDR10_SPACE));
      CHECK(ini == kept_ini && output::following.pending);
      CHECK((world.refused != 0) == (lists || to_hdr));
      const size_t line = last_log.find("refused for the running swap chain");
      CHECK(line != std::string::npos && last_log.find("refused for the running swap chain", line + 1) == std::string::npos);
      CHECK(last_log.find(lists ? "color space listed: yes" : "color space listed: no") != std::string::npos);
      // Accepted later: with Windows HDR on, although the check still does not list it.
      world.accepts = true;
      world.lists = lists || to_hdr ? lists : true;
      Present(&chain, 2.);
      CHECK(Shows(to_hdr ? output::HDR10 : output::SDR, to_hdr ? HDR10_SPACE : SDR_SPACE) && !output::following.pending);
    }
  }
  std::printf("PASS follow: a refused colour space changes nothing, is asked again and logged once\n");
  return 0;
}

// 13: the colour space refused when the chain was made, which the mod does not hear of: SDR's picture until the chain takes
// it. A chosen HDR10 made on the display without HDR and shown on the other, and Auto during the switch itself.
static int FollowRefusedAtStart() {
  for (const int setting : {output::HDR10, output::AUTO}) {
    for (const bool refused_again : {false, true}) {
      Fresh();
      StartFollowing(setting);
      world.hdr[FIRST_MONITOR] = (setting == output::AUTO);
      world.accepts = false;
      Chain chain;
      Make(&chain);
      CHECK(shader_encoding == static_cast<float>(output::HDR10) && chain.color_space == SDR_SPACE);
      world.monitor = (setting == output::AUTO) ? FIRST_MONITOR : SECOND_MONITOR;
      if (refused_again) {
        Present(&chain, 2.);
        CHECK(Shows(output::SDR, SDR_SPACE) && output::following.pending && world.refused != 0);
      }
      world.accepts = true;
      Present(&chain, refused_again ? 1. : 0.);
      CHECK(Shows(output::HDR10, HDR10_SPACE) && chain.color_space == HDR10_SPACE && world.color_spaces.size() == 1);
      Present(&chain, 2.);
      CHECK(!output::following.pending);
    }
  }
  // Refused, and Windows gives no answer: SDR's picture too, until there is one. A float chain has scRGB's colour space from
  // its start and keeps the picture it was made with.
  for (const int setting : {output::HDR10, output::SCRGB}) {
    Fresh();
    StartFollowing(setting);
    world.accepts = false;
    world.answers = false;
    Chain chain;
    Make(&chain);
    Present(&chain, 2.);
    CHECK(setting == output::HDR10 ? Shows(output::SDR, SDR_SPACE) : Shows(output::SCRGB, SCRGB_SPACE));
    world.accepts = true;
    world.answers = true;
    Present(&chain, 2.);
    CHECK(setting == output::HDR10 ? Shows(output::HDR10, HDR10_SPACE) : Shows(output::SCRGB, SCRGB_SPACE));
  }
  std::printf("PASS follow: a colour space refused at the chain's start is set as soon as it is taken\n");
  return 0;
}

// 14: another chain in the process: its output never stays on the game's, which stays the followed one.
static int FollowBesideOthers() {
  // Made between the game's chain and its first present, another API's and another window's.
  for (const auto api : {reshade::api::device_api::d3d12, reshade::api::device_api::d3d11}) {
    Fresh();
    StartFollowing(output::AUTO);
    Chain game;
    Make(&game);
    Chain other;
    other.chain_device.api = api;
    Make(&other);
    Present(&game, 2.);
    CHECK(output::followed_chain == &game);
    Present(&other, 2.);
    CHECK(output::followed_chain == &game);
    world.SetHdr(false);
    Present(&game);
    CHECK(Shows(output::SDR, SDR_SPACE) && game.color_space == SDR_SPACE);
  }

  // Started without Windows HDR, scRGB chosen, HDR came: HDR10 on 10 bits. The other's Decide says scRGB on a float chain.
  Fresh();
  StartFollowing(output::SCRGB);
  world.hdr = {{FIRST_MONITOR, false}, {SECOND_MONITOR, false}};
  Chain ten_bit;
  Make(&ten_bit);
  Present(&ten_bit, 2.);
  world.SetHdr(true);
  Present(&ten_bit, 2.);
  CHECK(Shows(output::HDR10, HDR10_SPACE));
  Chain other;
  Make(&other);
  Present(&ten_bit);
  CHECK(Shows(output::HDR10, HDR10_SPACE) && ten_bit.color_space == HDR10_SPACE);
  CHECK(renodx::mods::swapchain::target_format == reshade::api::format::r10g10b10a2_unorm);  // the next resize's

  // HDR10 chosen, SDR shown on the display without HDR beside one with it: the other's Decide keeps HDR10.
  Fresh();
  StartFollowing(output::HDR10);
  world.hdr[FIRST_MONITOR] = false;
  Chain beside;
  Make(&beside);
  Present(&beside, 2.);
  CHECK(Shows(output::SDR, SDR_SPACE));
  Chain tool;
  Make(&tool);
  Present(&beside);
  CHECK(Shows(output::SDR, SDR_SPACE) && beside.color_space == SDR_SPACE);
  // The same without an answer: the output the chain had.
  Present(&beside, 2.);
  Destroy(&tool);
  world.answers = false;
  Make(&tool);
  CHECK(shader_encoding == static_cast<float>(output::HDR10));
  Present(&beside);
  CHECK(Shows(output::SDR, SDR_SPACE));

  // The game's float chain shows SDR as linear light: another upgraded chain does not take the flag.
  Fresh();
  StartFollowing(output::SCRGB);
  world.hdr[SECOND_MONITOR] = false;
  Chain float_chain;
  Make(&float_chain);
  Present(&float_chain, 2.);
  world.SetHdr(false);
  Present(&float_chain, 2.);
  CHECK(Shows(output::SDR, SCRGB_SPACE, true));
  Chain second;
  Make(&second);
  Present(&second, 2.);
  Present(&float_chain);
  CHECK(Shows(output::SDR, SCRGB_SPACE, true) && output::followed_chain == &float_chain);
  // The game presents between the other chain's Decide and its init_swapchain.
  output::Decide(HWND{});
  Present(&float_chain);
  renodx::mods::swapchain::upgraded_swapchain_desc = reshade::api::swapchain_desc{};
  output::OnInitSwapchain(&second);
  renodx::mods::swapchain::upgraded_swapchain_desc.reset();
  CHECK(Shows(output::SDR, SCRGB_SPACE, true));

  // The followed chain goes: the next is followed from its first present, at the old address too.
  Destroy(&second);
  Destroy(&float_chain);
  CHECK(output::followed_chain == nullptr);
  Make(&float_chain);
  Present(&float_chain, 2.);
  CHECK(output::followed_chain == &float_chain && Shows(output::SDR, SDR_SPACE));
  world.SetHdr(true);
  Present(&float_chain);
  CHECK(Shows(output::HDR10, HDR10_SPACE));
  std::printf("PASS follow: another chain in the process keeps nothing of the game's output, nor its place\n");
  return 0;
}

// 16: a tool's upgraded chain presents between the end of the game's chain and its next one, from a window on the same
// display or on one without HDR: the game's window is still there, so the tool's chain never takes the place.
static int FollowToolWindow() {
  const HWND game_window = reinterpret_cast<HWND>(static_cast<uintptr_t>(1));
  const HWND tool_window = reinterpret_cast<HWND>(static_cast<uintptr_t>(2));
  for (const HMONITOR tool_monitor : {SECOND_MONITOR, FIRST_MONITOR}) {
    Fresh();
    StartFollowing(output::AUTO);
    world.hdr[SECOND_MONITOR] = false;
    world.windows = {game_window, tool_window};
    Chain game;
    game.window = game_window;
    Chain tool;
    tool.window = tool_window;
    const auto tool_presents = [&tool, tool_monitor] {
      world.monitor = tool_monitor;
      Present(&tool);
      world.monitor = FIRST_MONITOR;
    };
    const auto both_present = [&game, &tool_presents] {
      for (int frame = 0; frame < 240; ++frame) {
        Present(&game);
        tool_presents();
      }
    };
    Make(&game);
    Present(&game, 2.);
    Make(&tool);
    both_present();
    Destroy(&game);
    tool_presents();
    CHECK(output::followed_chain == nullptr);
    Make(&game);
    both_present();
    CHECK(output::followed_chain == &game && Shows(output::HDR10, HDR10_SPACE) && game.color_space == HDR10_SPACE);
    world.SetHdr(false);
    both_present();
    CHECK(Shows(output::SDR, SDR_SPACE) && game.color_space == SDR_SPACE);
    // The game's window is gone too: the next chain is another window's.
    Destroy(&game);
    world.windows.erase(game_window);
    tool_presents();
    CHECK(output::followed_chain == &tool);
  }
  std::printf("PASS follow: a chain of another window takes the place only once the game's window is gone\n");
  return 0;
}

// 15: the real question (DXGI only, no device): a new factory only where the kept one is not current, and a new chain's
// question leaves it alone: Decide can run on another thread than the present.
static int FollowFactory() {
  Fresh();
  StartFollowing(output::AUTO);
  output::follow_calls.display_hdr = output::FollowCalls{}.display_hdr;
  Chain chain;
  Make(&chain);
  CHECK(output::display_factory == nullptr);
  Present(&chain, 0.1);
  const Microsoft::WRL::ComPtr<IDXGIFactory1> kept = output::display_factory;  // held: another cannot get its address
  CHECK(kept != nullptr && output::FollowCalls{}.factory_current());
  world.monitor = SECOND_MONITOR;
  Present(&chain, 2.);
  CHECK(output::display_factory == kept);
  output::Decide(HWND{});
  CHECK(output::display_factory == kept);
  std::printf("PASS follow: the kept factory stays while it is current, and is the presenting thread's only\n");
  return 0;
}

// 6: other chains: not the mod's, 8-bit, D3D12. Then the game's own is still followed beside one of them.
static int FollowOtherChains() {
  Fresh();
  StartFollowing(output::AUTO);
  Chain game;
  const int before = world.questions;
  Chain not_upgraded;
  Make(&not_upgraded, false);
  Chain eight_bit;
  Make(&eight_bit, true, reshade::api::format::r8g8b8a8_unorm);
  Chain other_api;
  other_api.chain_device.api = reshade::api::device_api::d3d12;
  Make(&other_api);
  const int made = world.questions;
  CHECK(made == before + 2);  // Decide's own, for D3D11
  world.SetHdr(false);
  for (Chain* chain : {&not_upgraded, &eight_bit, &other_api}) {
    Present(chain, 2.);
    CHECK(world.questions == made && shader_encoding == static_cast<float>(output::HDR10) && world.color_spaces.empty());
    CHECK(output::followed_chain == nullptr);
  }
  world.SetHdr(true);
  Make(&game);
  Present(&game, 2.);
  world.SetHdr(false);
  Present(&game);
  CHECK(Shows(output::SDR, SDR_SPACE));
  // The game's chain goes and one that is not the mod's comes to its address: not followed.
  Present(&game, 2.);
  Destroy(&game);
  world.SetHdr(true);
  const int questions = world.questions;
  Present(&game, 2.);
  CHECK(world.questions == questions && shader_encoding == static_cast<float>(output::SDR));
  std::printf("PASS follow: other chains are left alone\n");
  return 0;
}

// 7: the limit on questions; a change starts the quick ones again, time without a window on screen does not count.
static int FollowQuestions() {
  for (const bool makes_factory : {true, false}) {
    Fresh();
    StartFollowing(output::AUTO);
    Chain chain;
    Make(&chain);
    world.factory_ever_current = false;
    world.makes_factory = makes_factory;
    world.questions = 0;
    Present(&chain, 60.);
    std::printf("  %s: %d questions in 60 s\n", makes_factory ? "a factory never current" : "no factory", world.questions);
    CHECK(world.questions <= 26 && world.questions >= 20 && output::following.pending);
  }

  // A television off for a minute: no answer, its factory current. When it wakes, at once and quickly again.
  Fresh();
  StartFollowing(output::AUTO);
  Chain chain;
  Make(&chain);
  Present(&chain, 2.);
  world.answers = false;
  world.SetHdr(false);
  Present(&chain, 60.);
  world.answers = true;
  ++world.displays;
  world.questions = 0;
  Present(&chain, 0.6);
  CHECK(world.questions >= 1 && Shows(output::SDR, SDR_SPACE));
  Present(&chain, 2.);
  CHECK(!output::following.pending);

  // Another monitor after a slow minute starts them again too.
  world.factory_ever_current = false;
  world.monitor = SECOND_MONITOR;
  Present(&chain, 60.);
  world.monitor = FIRST_MONITOR;
  world.questions = 0;
  Present(&chain, 5.);
  CHECK(world.questions >= 9 && world.questions <= 11);

  // Minimised for a minute while pending, with presents and without: the quick questions go on after it.
  for (const bool presents : {true, false}) {
    Fresh();
    StartFollowing(output::AUTO);
    Chain hidden;
    Make(&hidden);
    world.answers = false;
    Present(&hidden, 2.);
    world.minimised = true;
    world.questions = 0;
    if (presents) {
      Present(&hidden, 60.);
    } else {
      world.now_us += 60'000'000;
    }
    CHECK(world.questions == 0);
    world.minimised = false;
    Present(&hidden, 5.);
    CHECK(world.questions >= 9 && world.questions <= 11);
  }

  // A change at every present is not a question at every present.
  Fresh();
  StartFollowing(output::AUTO);
  Chain busy;
  Make(&busy);
  world.questions = 0;
  for (int frame = 0; frame < 1200; ++frame) {
    ++world.displays;
    Present(&busy);
  }
  CHECK(world.questions <= 21);
  std::printf("PASS follow: the limit on questions\n");
  return 0;
}

// 8: the presets: the first settled answer decides the first start; a flickering display saves nothing until it settles.
static int FollowPresets() {
  Fresh();
  StartFollowing(output::AUTO);
  world.hdr[FIRST_MONITOR] = false;
  world.hdr[SECOND_MONITOR] = false;
  Chain chain;
  Make(&chain);
  CHECK(output::first_start && sdr_applied == 0);
  Present(&chain);
  CHECK(sdr_applied == 0);
  Present(&chain, 2.);
  CHECK(sdr_applied == 1 && State().starts_with("sdr ") && !output::following.pending);

  world.flips = true;
  ++world.displays;
  auto kept_ini = ini;
  Present(&chain, 3.);
  CHECK(ini == kept_ini && sdr_applied == 1 && recommended_applied == 0);
  world.flips = false;
  world.hdr[FIRST_MONITOR] = true;
  Present(&chain, 2.);
  CHECK(sdr_applied == 1 && recommended_applied == 1 && State().starts_with("hdr ") && Shows(output::HDR10, HDR10_SPACE));
  world.SetHdr(false);
  Present(&chain, 2.);
  CHECK(sdr_applied == 2 && recommended_applied == 1);

  // A first start with Windows HDR on: never a preset, a later change neither.
  Fresh();
  StartFollowing(output::AUTO);
  Chain second;
  Make(&second);
  Present(&second, 2.);
  CHECK(State() == "off");
  world.SetHdr(false);
  Present(&second, 2.);
  CHECK(sdr_applied == 0 && recommended_applied == 0 && Shows(output::SDR, SDR_SPACE));
  std::printf("PASS follow: the presets switch once, after the answers settled\n");
  return 0;
}

// 9: minimised while Windows HDR goes.
static int FollowMinimised() {
  Fresh();
  StartFollowing(output::AUTO);
  Chain chain;
  Make(&chain);
  Present(&chain, 2.);
  const int questions = world.questions;
  world.minimised = true;
  world.SetHdr(false);
  Present(&chain, 5.);
  CHECK(world.questions == questions && world.color_spaces.empty() && Shows(output::HDR10, HDR10_SPACE));
  world.minimised = false;
  Present(&chain, 5.);
  CHECK(world.color_spaces.size() == 1 && Shows(output::SDR, SDR_SPACE));
  std::printf("PASS follow: nothing while minimised, one change after\n");
  return 0;
}

// 16: the SDR dither: on for an SDR output on a display that takes 8 bits a colour and nowhere else, by a new chain's answer and the
// followed one's; another display, Windows HDR and an answer that does not come move it.
static int SdrDither() {
  Fresh();
  StartFollowing(output::AUTO);
  output::config.follow_display = false;
  sdr_dither = 1.f;
  output::Apply(output::SDR);
  CHECK(sdr_dither == 0.f);  // the display not known yet
  for (const auto& [windows_hdr, setting, dither] : {
           std::tuple{output::WindowsHdr{.known = true, .on = false, .bits_per_color = 8}, output::AUTO, 1.f},
           std::tuple{output::WindowsHdr{.known = true, .on = false, .bits_per_color = 8}, output::SDR, 1.f},
           std::tuple{output::WindowsHdr{.known = true, .on = false, .bits_per_color = 0}, output::AUTO, 0.f},
           std::tuple{output::WindowsHdr{.known = true, .on = false, .bits_per_color = 6}, output::AUTO, 0.f},
           std::tuple{output::WindowsHdr{.known = true, .on = false, .bits_per_color = 10}, output::AUTO, 0.f},
           std::tuple{output::WindowsHdr{.known = true, .on = true, .bits_per_color = 8}, output::AUTO, 0.f},
           std::tuple{output::WindowsHdr{.known = true, .on = true, .bits_per_color = 8}, output::SDR, 0.f},
           std::tuple{output::WindowsHdr{.known = false, .on = false, .bits_per_color = 8}, output::AUTO, 0.f},
           std::tuple{output::WindowsHdr{.known = true, .on = false, .on_elsewhere = true, .bits_per_color = 8}, output::HDR10, 0.f},
       }) {
    output::config.setting = setting;
    sdr_dither = 0.5f;
    output::Decide(windows_hdr);
    CHECK(sdr_dither == dither);
  }
  for (const int setting : {output::AUTO, output::SCRGB}) {  // a 10-bit chain, a float one
    Fresh();
    StartFollowing(setting);
    world.bits = {{FIRST_MONITOR, 8u}, {SECOND_MONITOR, 10u}};
    world.hdr[SECOND_MONITOR] = false;
    Chain chain;
    Make(&chain);
    Present(&chain, 2.);
    CHECK(shader_encoding != static_cast<float>(output::SDR) && sdr_dither == 0.f);
    world.SetHdr(false);
    Present(&chain, 2.);
    CHECK(shader_encoding == static_cast<float>(output::SDR) && sdr_dither == 1.f);
    world.monitor = SECOND_MONITOR;
    Present(&chain, 2.);
    CHECK(shader_encoding == static_cast<float>(output::SDR) && sdr_dither == 0.f);
    world.monitor = FIRST_MONITOR;
    Present(&chain, 2.);
    CHECK(sdr_dither == 1.f);
    world.answers = false;
    ++world.displays;
    Present(&chain, 2.);
    CHECK(sdr_dither == 0.f);
    world.answers = true;
    Present(&chain, 20.);
    CHECK(sdr_dither == 1.f);
    world.SetHdr(true);
    Present(&chain, 2.);
    CHECK(sdr_dither == 0.f);
  }
  std::printf("PASS SDR dither: an SDR output on a display of 8 bits a colour, nowhere else\n");
  return 0;
}

// 11: without the flag (every other game) nothing is asked, set or kept.
static int FollowOff() {
  Fresh();
  StartFollowing(output::AUTO);
  output::config.follow_display = false;
  Chain chain;
  output::Decide(HDR_ON);
  output::OnInitSwapchain(&chain);
  world.SetHdr(false);
  Present(&chain, 2.);
  output::Follow(nullptr);  // tw_fault_watch's presents have no chain
  CHECK(world.questions == 0 && world.color_spaces.empty() && shader_encoding == static_cast<float>(output::HDR10));
  CHECK(output::followed_chain == nullptr);
  output::Uninstall();
  output::follow_calls = {};
  std::printf("PASS follow off: nothing\n");
  return 0;
}

// The player picks preset Off (settings.hpp's overlay).
static void PresetOff() {
  settings::preset_index = 0;
  for (const auto& callback : settings::on_preset_off_callbacks) callback();
}

static int PresetOffLook() {
  Fresh();
  settings::default_on_preset_off = nullptr;
  // An add-on without an SDR look (Configure never called, or none named): Off changes nothing.
  settings::Use(DLL_PROCESS_ATTACH, &rows, nullptr);
  PresetOff();
  CHECK(settings::on_preset_off_callbacks.empty() && sdr_applied == 0);
  settings::Use(DLL_PROCESS_DETACH, &rows, nullptr);

  settings::settings = &rows;
  settings::preset_index = 1;
  Start();
  settings::Use(DLL_PROCESS_ATTACH, &rows, nullptr);
  PlayerSets("tonemapper", 3.f);
  PlayerSets("bloom", 0.5f);
  PlayerSets("RayTracedSunShadows", 1.f);
  PresetOff();
  CHECK(sdr_applied == 1 && tonemapper == 0.f && bloom == 1.f && video_repair == 0.f);
  CHECK(traced_shadows == 1.f);
  CHECK(settings::preset_off_tooltip.starts_with("Off: "));
  // Nothing of it is saved: the player's preset comes back.
  CHECK(Saved("tonemapper") == "3" && Saved("bloom") == "0.5");
  settings::preset_index = 1;
  settings::LoadSettings(settings::global_name + "-preset1");
  CHECK(tonemapper == 3.f && bloom == 0.5f && video_repair == 1.f);

  // Detached and attached again in the same process: the add-on's `configured` skips a second Configure.
  settings::Use(DLL_PROCESS_DETACH, &rows, nullptr);
  settings::Use(DLL_PROCESS_ATTACH, &rows, nullptr);
  PresetOff();
  CHECK(sdr_applied == 2 && tonemapper == 0.f);
  settings::Use(DLL_PROCESS_DETACH, &rows, nullptr);

  // The add-on's own function wins (Rome II, Thrones).
  settings::Use(DLL_PROCESS_ATTACH, &rows, &RecommendedPreset);
  PresetOff();
  CHECK(sdr_applied == 2 && recommended_applied == 1);
  settings::Use(DLL_PROCESS_DETACH, &rows, nullptr);
  settings::settings = &rows;
  settings::preset_index = 1;
  std::printf("PASS preset Off: the SDR look once, unsaved, again after a new attach; the add-on's own function wins\n");
  return 0;
}

constexpr std::string_view USE = "settings::Use(DLL_PROCESS_ATTACH, &settings, ";
constexpr std::string_view LOOK = ".first_start_without_hdr = ";

static std::string ReadText(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::string text;
  for (std::string line; std::getline(file, line);) {
    if (line.ends_with('\r')) line.pop_back();
    const size_t first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos || line.compare(first, 2, "//") == 0) continue;  // rows kept as comments
    text += line + "\n";
  }
  return text;
}

// The strings between each `before` and the next quote.
static std::set<std::string> Quoted(const std::string& text, const std::string& before) {
  std::set<std::string> found;
  for (size_t at = text.find(before); at != std::string::npos; at = text.find(before, at + 1)) {
    const size_t start = at + before.size();
    found.insert(text.substr(start, text.find('"', start) - start));
  }
  return found;
}

// What the player's preset Off runs, as text: the add-on's own function to settings::Use, or Configure's look before that call
// with preset_off_rows; and every Apply function below it. Empty: Off changes nothing.
static std::string OffLook(const std::string& addon) {
  const size_t use = addon.find(USE);
  if (use == std::string::npos) return "";
  std::string look;
  if (addon.compare(use + USE.size(), 7, "nullptr") != 0) {
    look = addon.substr(use, addon.find("\n  }", use) - use);
    if (addon.compare(use + USE.size(), 1, "[") != 0) look = addon.substr(use, addon.find('\n', use) - use);
  } else {
    const size_t configure = addon.find("output_encoding::Configure({");
    const size_t attach = addon.find("bool AttachAddon(");
    if (configure == std::string::npos || addon.find("  ConfigureAddon();", attach) > use) return "";
    const std::string config = addon.substr(configure, addon.find("});", configure) - configure);
    const size_t named = config.find(LOOK);
    if (named == std::string::npos || config.compare(named + LOOK.size(), 7, "nullptr") == 0) return "";
    look = config.substr(named, config.find('\n', named) - named);
    if (const size_t rows_at = config.find(".preset_off_rows = "); rows_at != std::string::npos) {
      look += config.substr(rows_at, config.find('\n', rows_at) - rows_at);
    }
  }
  std::set<std::string> read;
  for (size_t at = look.find("Apply"); at != std::string::npos; at = look.find("Apply", at + 1)) {
    const std::string name = look.substr(at, look.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_", at) - at);
    const size_t body = addon.find("\nvoid " + name + "(");
    if (body == std::string::npos || !read.insert(name).second) continue;
    look += addon.substr(body, addon.find("\n}", body) - body);
  }
  return look;
}

// A key of the look whose row stands on a graphics page: one of the shared pages' rows, or the add-on's own in such a section.
static std::string GraphicsKey(const std::string& look, const std::string& addon, const std::set<std::string>& shared_rows) {
  for (const std::string& key : Quoted(look, "{\"")) {
    if (shared_rows.contains(key)) return key;
    const size_t row = addon.find(".key = \"" + key + "\"");
    if (row == std::string::npos) continue;
    const size_t section = addon.find(".section = ", row);
    const std::string name = addon.substr(section, addon.find('\n', section) - section);
    // "Game's Graphics" (Divinity 1) holds the game's own shadows and reflections: their value in the look is the game's.
    if (name.find("_SECTION") != std::string::npos
        || (name.find("Graphics") != std::string::npos && name.find("\"Game's Graphics\"") == std::string::npos)) return key;
  }
  return "";
}

static int EveryAddonsOffLook(const std::filesystem::path& root) {
  const std::filesystem::path games = root / "src" / "games";
  std::set<std::string> shared_rows;
  for (const char* header : {"feature_settings.hpp", "graphics_page.hpp", "lighting_settings.hpp", "rt_scene.hpp"}) {
    const std::string text = ReadText(games / "twattila" / header);
    shared_rows.merge(Quoted(text, ".key = \""));
    shared_rows.merge(Quoted(text, ".match = \""));
  }
  CHECK(shared_rows.contains("RayTracedSunShadows") && shared_rows.contains("AntiAliasingDlssMode") && shared_rows.contains("ssr_quality"));
  int addons = 0;
  int by_configure = 0;
  int failed = 0;
  for (const auto& folder : std::filesystem::directory_iterator(games)) {
    const std::string addon = ReadText(folder.path() / "addon.cpp");
    const std::string name = folder.path().filename().string();
    if (name != "twattila" && addon.find("/twattila/") == std::string::npos) continue;
    ++addons;
    const std::string look = OffLook(addon);
    const std::string graphics_key = GraphicsKey(look, addon, shared_rows);
    if (Quoted(look, "{\"").empty()) {
      std::printf("FAIL preset Off of %s leaves the add-on's picture\n", name.c_str());
      ++failed;
      continue;
    }
    if (!graphics_key.empty()) {
      std::printf("FAIL preset Off of %s changes the graphics row %s\n", name.c_str(), graphics_key.c_str());
      ++failed;
      continue;
    }
    // CONTROL: a graphics key set by the look.
    std::string with_graphics = addon;
    size_t body = addon.find("\nvoid ApplySdrPreset(");
    if (name == "ruse") body = addon.find("\nvoid ApplyDefaultLook(");
    if (name == "divinity2originalsindefinitive") body = addon.find("\nvoid ApplyResetPreset(");
    CHECK(body != std::string::npos);
    with_graphics.insert(addon.find("{\n", body) + 2, "  renodx::utils::settings::UpdateSettings({{\"RayTracedSunShadows\", 0.f}});\n");
    CHECK(GraphicsKey(OffLook(with_graphics), with_graphics, shared_rows) == "RayTracedSunShadows");
    // CONTROL: the look taken out of Use, then out of Configure.
    std::string without = addon;
    without.insert(without.find(USE) + USE.size(), "nullptr);  // ");
    if (!OffLook(without).empty()) {
      ++by_configure;
      without.insert(without.find(LOOK, without.find("output_encoding::Configure({")) + LOOK.size(), "nullptr,  // ");
    }
    CHECK(OffLook(without).empty());
  }
  if (failed != 0) return 1;
  std::printf("PASS preset Off in every add-on: %d looks, %d by Configure, none with a graphics key; CONTROL each is named without its look "
              "and with a graphics key\n", addons, by_configure);
  CHECK(addons == 16 && by_configure == 15);
  return 0;
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
  control = (argc > 1 && std::strcmp(argv[1], "control") == 0);
  settings::settings = &rows;
  if (control) {
    const int result = HdrFirstStart();
    std::printf("control: %s\n", (result == 0) ? "passed (the test cannot see the missing mark)" : "failed as it must");
    return result;
  }
  if (SdrFirstStart() != 0 || HdrFirstStart() != 0 || PlayerChanged() != 0 || PeakFollowsDisplay() != 0 || NewerAddon() != 0 || OtherStarts() != 0 || FirstStartKeys() != 0
      || NotConfigured() != 0 || GameOwnedOutput() != 0 || DefaultHdr() != 0 || RyseConfig() != 0 || PresetOffLook() != 0) {
    return 1;
  }
  const int follow_failures = FollowSwitch() + FollowDisplays() + FollowNoAnswer() + FollowRefused() + FollowRefusedAtStart() + FollowOtherChains() + FollowBesideOthers() + FollowToolWindow() + FollowFactory() + FollowQuestions()
                              + FollowPresets() + FollowMinimised() + SdrDither() + FollowOff();
  if (follow_failures != 0) {
    std::printf("%d Follow rows failed\n", follow_failures);
    return 1;
  }
  if (argc > 1 && EveryAddonsOffLook(argv[1]) != 0) return 1;
  std::printf("ALL PASS\n");
  return 0;
}
