// The Ray Tracing Denoiser row on an AMD card and what the add-on does with AMD FSR Ray Regeneration (R-2413), CPU only: the real
// graphics_page.hpp, rt_scene.hpp, ray_regeneration.hpp and dlaa_bridge.hpp, no helper, no graphics card, none of AMD's code.
// Bars (12-25, before the first run):
// G1 The page: the row of three only while the helper says that AMD's denoiser can run, else the old row of two; none of them
//    while Ray Reconstruction denoises (chosen alone hides nothing). Grass Shadow Fix clickable at NRD and AMD's, Faster AO and
//    the screen's own smoothing by the denoiser that runs.
// G2 Another card (NVIDIA's, Intel's, not read yet): the row never gets a key, ReShade.ini not one line, also when presets are saved.
// G3 An AMD card: AMD's by default, a saved choice read back.
// G4 SettingsOf over the vendor x the helper's answer x both rows: AMD's asked for on an AMD card at the third place whatever the
//    helper answers, NRD beside it; every other card as the old row says.
// G5 Reset, RT/PT and No RT/PT leave the AMD card's row where it is, also at the NRD of a stop; the other cards' row as before.
// G6 The helper ended inside AMD's code, or says that an earlier one did: NRD, saved in all three presets, one line, once each time
//    it is said; nothing while the helper lives, at another choice, or for a helper that ends for a fresh one.
// G7 The G-buffer guides before the trace: also for the rays' Light Bounce alone with AMD's, as before without it.
// G8 The marker file at the add-on's end: a living helper's calls are no stop; a stuck or gone one's stay. A helper that ended
//    inside AMD's code while the game runs counts at once.
// Each edited line (run.ps1's mutants) has to fail its own gate.
#define ImTextureID ImU64  // as the add-ons, before ReShade's header: ImGui through its function table

#include <windows.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/graphics_page.hpp"

namespace bridge_api = twattila::dlaa_bridge;
namespace core = twattila::rt_scene;
namespace feature = twattila::feature_settings;
namespace page = twattila::graphics_page;
namespace regeneration = twattila::ray_regeneration;
using Marker = twattila::dlaa_helper::RrgMarker;
using MarkerFile = twattila::dlaa_helper::RrgMarkerFile;
using Step = twattila::dlaa_helper::RrgStep;
using Setting = renodx::utils::settings::Setting;

static std::map<std::pair<std::string, std::string>, std::string> config;
static int stop_lines = 0;

extern "C" __declspec(dllexport) const char* const NAME = "Denoiser row test";

extern "C" {
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* text) {
  stop_lines += (std::strstr(text, "AMD FSR Ray Regeneration stopped") != nullptr ? 1 : 0);
}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char* section, const char* key, char* value, size_t* size) {
  const auto found = config.find({section, key});
  if (found == config.end()) return false;
  if (value != nullptr) strcpy_s(value, *size, found->second.c_str());
  *size = found->second.size();
  return true;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char* section, const char* key, const char* value) {
  if (value == nullptr) {
    config.erase({section, key});
  } else {
    config[{section, key}] = value;
  }
}
}

#define EXPECT(condition)                                                              \
  do {                                                                                 \
    if (!(condition)) {                                                                \
      if (tw_row_mutant == 0) std::printf("  line %d: %s\n", __LINE__, #condition);    \
      return false;                                                                    \
    }                                                                                  \
  } while (false)

constexpr uint32_t NVIDIA = 0x10DE;
constexpr uint32_t INTEL = 0x8086;
constexpr uint32_t AMD = regeneration::AMD_VENDOR;

// A game's start on `vendor`'s card: the page made anew, the helper's block empty.
struct Game {
  feature::SssSliders shadows;
  feature::AaSliders aa = {.method = 6.f};
  core::Sliders rays;
  float ssao_mode = 0.f;
  float strength = 1.f;
  float hierarchical = 0.f;
  std::vector<Setting*> settings;
  std::unique_ptr<bridge_api::Shared> block = std::make_unique<bridge_api::Shared>();

  explicit Game(uint32_t vendor, bool unified = false) {
    bridge_api::gpu_vendor.store(vendor);
    bridge_api::bridge.shared = block.get();
    bridge_api::bridge.watchdog.failed.store(false);
    bridge_api::bridge.reconstructing = false;
    feature::AppendSss(&settings, &shadows);
    feature::AppendAa(&settings, &aa, true, true);
    core::AppendSettings(&settings, &rays, &aa, true, true, feature::AA_SECTION, &strength);
    settings.push_back(new Setting{.key = "light_bounce_denoise", .binding = new float(0.f), .label = "Smoothing", .section = feature::AA_SECTION});
    page::Apply(&settings, {.aa = &aa, .sss = &shadows, .rt = &rays, .ssao_mode = &ssao_mode, .light_bounce_strength = &strength,
                            .ssr_hierarchical = &hierarchical, .unified = unified, .nrd_exact = true, .every_row = false});
    renodx::utils::settings::settings = &settings;
    for (const Setting* setting : settings) {
      if (setting->label.starts_with("More Options")) setting->on_draw();
    }
  }
  ~Game() { bridge_api::bridge.shared = nullptr; }
  Game(const Game&) = delete;
  Game& operator=(const Game&) = delete;

  [[nodiscard]] Setting* Row(const std::string& key) const {
    const auto found = std::ranges::find(settings, key, &Setting::key);
    return found == settings.end() ? nullptr : *found;
  }
};

static size_t Saved(const char* key) {
  return static_cast<size_t>(std::ranges::count_if(config, [key](const auto& entry) { return entry.first.second == key; }));
}
static std::string Saved(const char* section, const char* key) {
  const auto found = config.find({section, key});
  return found == config.end() ? "" : found->second;
}

static bool PageRows() {
  Game game(AMD);
  regeneration::Update();
  const Setting* every_card = game.Row("RayTracingDenoiser");
  const Setting* amd = game.Row(regeneration::KEY);
  EXPECT(every_card != nullptr && amd != nullptr && amd == regeneration::row);
  EXPECT(every_card->labels == (std::vector<std::string>{"Built-in", "NRD"}) && every_card->default_value == 1.f);
  EXPECT(amd->labels == (std::vector<std::string>{"Built-in", "NRD", "AMD FSR Ray Regeneration"}) && amd->default_value == 2.f && amd->label == every_card->label);
  EXPECT(amd->section == every_card->section);
  EXPECT(every_card->is_visible() && !amd->is_visible());
  game.block->rt_di_ok = ~bridge_api::RT_DI_OK_RAY_REGENERATION;
  EXPECT(every_card->is_visible() && !amd->is_visible());
  game.block->rt_di_ok = bridge_api::RT_DI_OK_RAY_REGENERATION;
  EXPECT(!every_card->is_visible() && amd->is_visible());
  game.aa.method = 5.f;
  game.aa.ray_reconstruction = 1.f;
  EXPECT(!every_card->is_visible() && amd->is_visible());
  bridge_api::bridge.reconstructing = true;
  EXPECT(!every_card->is_visible() && !amd->is_visible());
  bridge_api::bridge.reconstructing = false;
  game.aa.method = 0.f;
  EXPECT(!every_card->is_visible() && !amd->is_visible());
  game.aa.method = 6.f;
  // The rows that go by the denoiser that runs: `old` and `own` differ, the helper's answer picks.
  page::ChooseAo({.aa = &game.aa, .sss = &game.shadows, .rt = &game.rays, .ssao_mode = &game.ssao_mode, .light_bounce_strength = &game.strength}, page::AO_RAYS);
  game.rays.light_bounce = 1.f;
  game.rays.sun_softness = 0.5f;
  const Setting* grass = game.Row("RayTracedGrassShadowFix");
  const Setting* faster = game.Row("RayTracedFasterAo");
  const Setting* smoothing = game.Row("light_bounce_denoise");
  const Setting* exact = game.Row("RayTracedNrdExact");
  EXPECT(grass != nullptr && faster != nullptr && smoothing != nullptr && exact != nullptr && exact->default_value == 0.f);
  for (const bool offered : {false, true}) {
    game.block->rt_di_ok = (offered ? bridge_api::RT_DI_OK_RAY_REGENERATION : 0u);
    for (int old = 0; old < 2; ++old) {
      for (int own = 0; own < 3; ++own) {
        game.rays.denoiser = static_cast<float>(old);
        game.rays.denoiser_fsr = static_cast<float>(own);
        const int runs = (offered ? own : old);
        EXPECT(grass->is_enabled());
        EXPECT(faster->is_visible() == (runs != regeneration::DENOISER_BUILT_IN));
        EXPECT(exact->is_visible() == (runs == regeneration::DENOISER_NRD));
        EXPECT(smoothing->is_visible() == (!twattila::light_bounce::NRD_BUILT || runs == regeneration::DENOISER_BUILT_IN));
      }
    }
  }
  // ReSTIR PT runs with every denoiser but Built-in (G4's HelperDenoises), and Global Illumination says so.
  const Game with_restir_pt(AMD, true);
  EXPECT(std::ranges::count_if(with_restir_pt.settings, [](const Setting* setting) {
           return setting->tooltip.find("ReSTIR PT (Experimental)") != std::string::npos
                  && setting->tooltip.find("Ray Tracing Denoiser other than Built-in") != std::string::npos;
         }) == 1);
  return true;
}

static bool OtherCards() {
  for (const uint32_t vendor : {0u, NVIDIA, INTEL}) {
    config.clear();
    Game game(vendor);
    config.clear();  // the page's own revisions
    game.block->rt_di_ok = bridge_api::RT_DI_OK_RAY_REGENERATION_STOPPED;
    for (int frame = 0; frame < 3; ++frame) regeneration::Update();
    EXPECT(regeneration::row->key.empty() && config.empty() && stop_lines == 0);
    renodx::utils::settings::LoadSettings("renodx-preset1");
    for (const char* preset : {"renodx-preset1", "renodx-preset2", "renodx-preset3"}) renodx::utils::settings::SaveSettings(preset);
    EXPECT(Saved(regeneration::KEY) == 0 && Saved("") == 0 && Saved("RayTracingDenoiser") == 3);
  }
  return true;
}

static bool SavedChoice() {
  for (const int saved : {-1, 0, 1, 2}) {
    config.clear();
    if (saved >= 0) config[{"renodx-preset1", regeneration::KEY}] = std::to_string(saved);
    Game game(AMD);
    regeneration::Update();
    const int want = (saved >= 0 ? saved : regeneration::DENOISER_RAY_REGENERATION);
    EXPECT(regeneration::row->key == regeneration::KEY && game.rays.denoiser_fsr == static_cast<float>(want));
    renodx::utils::settings::SaveSettings("renodx-preset1");
    EXPECT(Saved("renodx-preset1", regeneration::KEY) == std::to_string(want));
    // The player's own change stands over the next frames.
    regeneration::row->Set(1.f)->Write();
    regeneration::Update();
    EXPECT(game.rays.denoiser_fsr == 1.f);
  }
  return true;
}

// NVIDIA's NRD takes the torches of Path-Traced Torch Light with these settings.
static bool TorchesToNrd(const core::Settings& settings) {
  core::Update(settings);
  return core::internal::torch_pair_wanted.load();
}

static bool SentSettings() {
  struct End {
    ~End() {
      bridge_api::bridge.reconstruction_answered = false;
      core::Update({});
    }
  } end;
  for (const uint32_t vendor : {0u, NVIDIA, INTEL, AMD}) {
    Game game(vendor);
    game.rays.light_bounce = 1.f;
    game.rays.sun_shadows = 1.f;
    game.rays.torch_di = 1.f;
    for (const bool offered : {false, true}) {
      game.block->rt_di_ok = (offered ? bridge_api::RT_DI_OK_RAY_REGENERATION : 0u);
      for (int old = 0; old < 2; ++old) {
        for (int own = 0; own < 3; ++own) {
          game.rays.denoiser = static_cast<float>(old);
          game.rays.denoiser_fsr = static_cast<float>(own);
          const core::Settings sent = core::SettingsOf(game.rays, game.aa, 1.f);
          EXPECT(sent.ray_regeneration == (vendor == AMD && own == regeneration::DENOISER_RAY_REGENERATION));
          const int runs = (offered ? own : old);
          EXPECT(sent.nrd == (runs != regeneration::DENOISER_BUILT_IN));
          EXPECT(!sent.nrd_exact);
          // Whether ReSTIR PT's light has a denoiser: NRD, also beside AMD's.
          EXPECT(core::HelperDenoises(game.rays, false) == (runs != regeneration::DENOISER_BUILT_IN) && core::HelperDenoises(game.rays, true));
          EXPECT(sent.torch_di && sent.local_lights && TorchesToNrd(sent));  // whoever cleans the rest
          game.rays.nrd_exact = 1.f;
          EXPECT(core::SettingsOf(game.rays, game.aa, 1.f).nrd_exact == (runs == regeneration::DENOISER_NRD));
          feature::AaSliders reconstructs = game.aa;
          reconstructs.method = 5.f;
          reconstructs.ray_reconstruction = 1.f;
          EXPECT(!feature::Reconstructing(reconstructs) || !core::SettingsOf(game.rays, reconstructs, 1.f).nrd_exact);
          // Ray Reconstruction takes the torches from its choice on, NRD once it was refused.
          if (feature::Reconstructing(reconstructs)) {
            const core::Settings chosen = core::SettingsOf(game.rays, reconstructs, 1.f);
            bridge_api::bridge.reconstruction_answered = false;
            EXPECT(!TorchesToNrd(chosen));
            bridge_api::bridge.reconstruction_answered = true;  // `reconstructing` is false
            EXPECT(TorchesToNrd(chosen));
          }
          // Refused by the helper, NRD cleans, and the page shows the row.
          bridge_api::bridge.rr_refused = true;
          EXPECT(core::SettingsOf(game.rays, reconstructs, 1.f).nrd_exact == (runs == regeneration::DENOISER_NRD));
          bridge_api::bridge.rr_refused = false;
          game.rays.nrd_exact = 0.f;
        }
      }
    }
  }
  // A game without the page's row (its own menu): never asked for.
  Game game(AMD);
  game.rays.denoiser_fsr = 2.f;
  regeneration::row = nullptr;
  game.block->rt_di_ok = bridge_api::RT_DI_OK_RAY_REGENERATION;
  EXPECT(!core::SettingsOf(game.rays, game.aa, 1.f).ray_regeneration && core::SettingsOf(game.rays, game.aa, 1.f).nrd);
  return true;
}

static bool Buttons() {
  for (const uint32_t vendor : {NVIDIA, AMD}) {
    Game game(vendor);
    regeneration::Update();
    int buttons = 0;
    for (const Setting* button : game.settings) {
      if (button->group != "page-presets") continue;
      ++buttons;
      for (const float kept : {0.f, 1.f, 2.f}) {
        regeneration::row->Set(kept)->Write();
        game.Row("RayTracingDenoiser")->Set(0.f)->Write();
        button->on_change();
        EXPECT(game.rays.denoiser == 1.f);
        EXPECT(game.rays.denoiser_fsr == kept);
      }
    }
    EXPECT(buttons == 3);
  }
  // AMD's code stopped the helper: no button brings it back, on the page or in ReShade.ini.
  Game game(AMD);
  game.block->rt_di_ok = bridge_api::RT_DI_OK_RAY_REGENERATION;
  regeneration::Update();
  regeneration::row->Set(2.f)->Write();
  game.block->rt_di_ok = bridge_api::RT_DI_OK_RAY_REGENERATION | bridge_api::RT_DI_OK_RAY_REGENERATION_STOPPED;
  regeneration::Update();
  EXPECT(game.rays.denoiser_fsr == 1.f);
  for (const Setting* button : game.settings) {
    if (button->group == "page-presets") button->on_change();
    regeneration::Update();
    EXPECT(game.rays.denoiser_fsr == 1.f);
  }
  renodx::utils::settings::SaveSettings("renodx-preset1");
  EXPECT(Saved("renodx-preset1", regeneration::KEY) == "1");
  return true;
}

// A process of this program that only waits, as a helper.
static HANDLE StandIn() {
  std::array<wchar_t, MAX_PATH> path = {};
  GetModuleFileNameW(nullptr, path.data(), MAX_PATH);
  std::wstring command = L"\"" + std::wstring(path.data()) + L"\" wait";
  STARTUPINFOW startup = {.cb = sizeof(STARTUPINFOW)};
  PROCESS_INFORMATION made = {};
  if (!CreateProcessW(path.data(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &made)) return nullptr;
  CloseHandle(made.hThread);
  return made.hProcess;
}

static bool CrashAnswer() {
  auto& bridge = bridge_api::bridge;
  constexpr uint32_t INSIDE = bridge_api::RT_DI_OK_RAY_REGENERATION | bridge_api::RT_DI_OK_RAY_REGENERATION_INSIDE;
  const auto start = [](Game* game) {
    config.clear();
    game->block->rt_di_ok = bridge_api::RT_DI_OK_RAY_REGENERATION;
    regeneration::Update();  // nothing said: the next time is a new one
    stop_lines = 0;
    regeneration::row->Set(2.f)->Write();
  };
  const auto to_nrd = [](const Game& game) {
    return game.rays.denoiser_fsr == 1.f && stop_lines == 1 && Saved("renodx-preset1", regeneration::KEY) == "1"
           && Saved("renodx-preset2", regeneration::KEY) == "1" && Saved("renodx-preset3", regeneration::KEY) == "1";
  };
  const auto nothing = [](const Game& game) { return game.rays.denoiser_fsr == 2.f && stop_lines == 0 && Saved(regeneration::KEY) == 0; };
  Game game(AMD);
  // An earlier helper, or the card with AMD's work in it.
  start(&game);
  game.block->rt_di_ok = bridge_api::RT_DI_OK_RAY_REGENERATION_STOPPED;
  for (int frame = 0; frame < 3; ++frame) regeneration::Update();
  EXPECT(to_nrd(game));
  // Chosen again by the player while the word stands: kept, the helper tries it.
  regeneration::row->Set(2.f)->Write();
  for (int frame = 0; frame < 3; ++frame) regeneration::Update();
  EXPECT(game.rays.denoiser_fsr == 2.f && stop_lines == 1);
  // Said, gone and said again: a second time.
  game.block->rt_di_ok = bridge_api::RT_DI_OK_RAY_REGENERATION;
  regeneration::Update();
  game.block->rt_di_ok = bridge_api::RT_DI_OK_RAY_REGENERATION | bridge_api::RT_DI_OK_RAY_REGENERATION_STOPPED;
  regeneration::Update();
  EXPECT(game.rays.denoiser_fsr == 1.f && stop_lines == 2);
  // This helper, inside AMD's code: living, then ended.
  bridge.process = StandIn();
  EXPECT(bridge.process != nullptr);
  start(&game);
  game.block->rt_di_ok = INSIDE;
  regeneration::Update();
  const bool while_alive = nothing(game);
  bridge.watchdog.failed.store(true);
  regeneration::Update();
  regeneration::Update();
  const bool ended = to_nrd(game);
  // Ended elsewhere, and at another choice.
  bridge.watchdog.failed.store(false);
  start(&game);
  bridge.watchdog.failed.store(true);
  regeneration::Update();
  const bool elsewhere = nothing(game);
  bridge.watchdog.failed.store(false);
  start(&game);
  regeneration::row->Set(0.f)->Write();
  game.block->rt_di_ok = INSIDE;
  bridge.watchdog.failed.store(true);
  regeneration::Update();
  const bool at_built_in = game.rays.denoiser_fsr == 0.f && stop_lines == 0 && Saved(regeneration::KEY) == 0;
  // A helper that ends for a fresh one: that one says it.
  TerminateProcess(bridge.process, bridge_api::HELPER_EXIT_RESTART);
  WaitForSingleObject(bridge.process, INFINITE);
  bridge.watchdog.failed.store(false);
  start(&game);
  game.block->rt_di_ok = INSIDE;
  bridge.watchdog.failed.store(true);
  regeneration::Update();
  const bool for_a_fresh_one = nothing(game);
  bridge.watchdog.failed.store(false);
  CloseHandle(std::exchange(bridge.process, nullptr));
  EXPECT(while_alive);
  EXPECT(ended);
  EXPECT(elsewhere);
  EXPECT(at_built_in);
  EXPECT(for_a_fresh_one);
  return true;
}

static bool Guides() {
  for (uint32_t set = 0; set < 128; ++set) {
    const auto on = [set](uint32_t bit) { return ((set >> bit) & 1u) != 0u; };
    core::Settings settings = {.sun_shadows = on(0), .ambient_occlusion = on(1), .ambient_half = on(2), .light_bounce = on(3), .path_tracing = on(4)};
    const bool nrd = on(5);
    settings.nrd = nrd;
    settings.sun_softness = 1.f;
    // As the add-on said it before AMD's; the soft sun at Built-in is SIGMA's too.
    const bool before = (on(1) && on(2)) || (!nrd && on(0)) || (nrd && (on(1) || on(0) || (on(3) && on(4))));
    settings.ray_regeneration = on(6);
    EXPECT(core::internal::TraceTakesGuides(settings, nrd, false) == (before || (nrd && on(6) && on(3))));
  }
  return true;
}

static bool MarkerAtTheEnd() {
  auto& bridge = bridge_api::bridge;
  bridge.shared = nullptr;
  const std::filesystem::path path = bridge_api::internal::RayRegenerationMarker(bridge_api::internal::HelperPath());
  std::error_code ignored;
  const auto read = [&path] {
    MarkerFile file = {};
    std::ifstream(path, std::ios::binary).read(reinterpret_cast<char*>(&file), sizeof(file));
    return file;
  };
  const auto stops = [](const MarkerFile& file) { return std::ranges::any_of(file.running, [](auto count) { return count != 0; }); };
  // A helper with one loss behind it, inside a dispatch.
  const auto inside = [&] {
    std::filesystem::remove(path, ignored);
    std::string error;
    Marker marker;
    if (!marker.Open(path, 1, 1, 1, &error)) return false;
    marker.Lost(false, 0);
    marker.Raise(Step::DISPATCH);
    return true;
  };
  const auto verdict_next_start = [&](uint64_t session) {
    std::string error;
    Marker marker;
    return marker.Open(path, 1, 1, session, &error) ? marker.Verdict() : Step::NONE;
  };
  enum class Helper : uint8_t { LIVES, STUCK, GONE };
  for (const Helper helper : {Helper::LIVES, Helper::STUCK, Helper::GONE}) {
    EXPECT(inside());
    bridge.process = StandIn();
    EXPECT(bridge.process != nullptr);
    if (helper == Helper::GONE) {
      TerminateProcess(bridge.process, 5);
      WaitForSingleObject(bridge.process, INFINITE);
    }
    bridge.watchdog.failed.store(helper == Helper::STUCK);
    bridge_api::internal::StopSession();
    bridge.watchdog.failed.store(false);
    const MarkerFile left = read();
    EXPECT(bridge.process == nullptr && stops(left) == (helper != Helper::LIVES) && left.losses == 1 && left.faulted == 0);
  }
  // Ended by itself with the game alive: a verdict at the game's next start; without the word it could be the game's kill.
  EXPECT(inside() && verdict_next_start(2) == Step::NONE);
  EXPECT(inside());
  Marker::EndedInside(path);
  const MarkerFile left = read();
  EXPECT(left.faulted == 1 && stops(left) && left.losses == 1);
  EXPECT(verdict_next_start(2) == Step::DISPATCH);
  // No file (no AMD card): none made. Another's file: not touched.
  std::filesystem::remove(path, ignored);
  Marker::EndedInside(path);
  Marker::EndedOrdinarily(path);
  EXPECT(!std::filesystem::exists(path));
  MarkerFile other = {};
  std::ranges::fill(other.running, static_cast<decltype(other.running)::value_type>(3));
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(&other), sizeof(other));
  Marker::EndedInside(path);
  Marker::EndedOrdinarily(path);
  const MarkerFile kept = read();
  std::filesystem::remove(path, ignored);
  EXPECT(std::memcmp(&kept, &other, sizeof(other)) == 0);
  return true;
}

struct Gate {
  const char* name;
  bool (*passes)();
};
static constexpr std::array<Gate, 8> GATES = {{
    {"G1 the page's rows", PageRows},
    {"G2 other cards' files", OtherCards},
    {"G3 the saved choice", SavedChoice},
    {"G4 what is sent", SentSettings},
    {"G5 the buttons", Buttons},
    {"G6 AMD's code stopped", CrashAnswer},
    {"G7 the guides", Guides},
    {"G8 the marker at the end", MarkerAtTheEnd},
}};

int main(int count, char** /*arguments*/) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (count > 1) {
    Sleep(60000);
    return 0;
  }
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  // More Options, the one thing of ImGui's the page draws here: open.
  static imgui_function_table drawn = {};
  drawn.PushStyleColor2 = [](ImGuiCol, const ImVec4&) {};
  drawn.PopStyleColor = [](int) {};
  drawn.TreeNodeEx = [](const char*, ImGuiTreeNodeFlags) { return true; };
  imgui_function_table_instance() = &drawn;
  int failures = 0;
  for (const Gate& gate : GATES) {
    stop_lines = 0;
    const bool passed = gate.passes();
    std::printf("%s: %s\n", passed ? "PASS" : "FAIL", gate.name);
    failures += (passed ? 0 : 1);
  }
  struct Mutant {
    int number;
    size_t gate;
    const char* what;
  };
#define X(number, gate, what) {number, gate, what},
  constexpr std::array ROW_MUTANTS_LIST = std::to_array<Mutant>({ROW_MUTANTS(X)});
#undef X
  for (const Mutant& mutant : ROW_MUTANTS_LIST) {
    tw_row_mutant = mutant.number;
    stop_lines = 0;
    const bool caught = !GATES[mutant.gate].passes();
    tw_row_mutant = 0;
    std::printf("%s: %s in %s\n", caught ? "PASS caught" : "FAIL not caught", mutant.what, GATES[mutant.gate].name);
    failures += (caught ? 0 : 1);
  }
  std::printf(failures == 0 ? "DENOISER ROW: ALL PASSED\n" : "DENOISER ROW: %d FAILED\n", failures);
  return failures;
}
