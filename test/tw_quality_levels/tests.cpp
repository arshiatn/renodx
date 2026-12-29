// RT/PT Quality, the row under the RT/PT button (R-3238), CPU only: the real graphics_page.hpp, rays_preset.hpp and rt_scene.hpp as Attila 64
// compiles them, a made-up settings store and a made-up card's maker; no helper, no graphics card.
// Bars (12-25, before the first run): every gate is equal or not, there is no margin.
// G1 What each level writes: the table below, written by hand, not read from the product. The newest table's High = RAYS_PRESET.
// G2 Which levels are offered, by card, upscaler and what is ray-traced; the same while the page stands at Low.
// G3 The ways back from Low: to High as if Low had never been, to Reset and No RT/PT as those buttons alone.
// G4 Which level the page shows: a row changed by hand is Custom, and Custom is never saved.
// G5 A saved level against another build's table: by its number, once a start and once a change of slot, never what a player changed.
// G6 ReSTIR PT: chosen before Low or after it, the same page.
// G7 A test script's word presses a level as the row does.
// G8 (12-26, defaults_1226) Ray Reconstruction (NVIDIA's Default) and Water Caustics (1) on by default: a new player's, and a file saved at an
//    old default once; any other saved value, and an Off chosen since, stays.
// G9 (12-26) Without rays nothing of Ray Reconstruction runs, nor do its render sizes hide or show a mode of DLSS's.
// G10 (12-26, low_level_1226) The ray-traced bounce's size: Low's Half is half of the rendered size on every card without Ray Reconstruction,
//    whatever the render scale, and rests under it; the player's change of upscaler moves it without a press.
// G11 (12-26) Auto RT/PT Quality: the helper's word (RTX Remix's level for this card) is the level written, nothing else.
// G13 (12-29) No setting for the reflections' occlusion on any card: always whole while the paths bring the sky, none beside the rays' whole
//    reflections, whatever is saved [NV: RTXPT 1.9.0 IntroSampleUI.cpp:50, :394].
// G12 (12-29, R-3741) A file with Balanced ReSTIR Light's step Off: the default once, no level turns into Custom by it.
// G14 Torch Light Quality: each step, saved and read by the next start, asks the helper for NVIDIA's preset of its name.
// Water Caustics (12-26): Low takes them, and a level above gives back the strength that Low took; there they are the player's.
// Each edited line (run.ps1's mutants) has to fail its own gate.
#define ImTextureID ImU64  // as the add-ons, before ReShade's header: ImGui through its function table

#include <windows.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/graphics_page.hpp"
#include "src/games/twattila/dlaa_helper/rt_di_presets.hpp"

namespace bridge_api = twattila::dlaa_bridge;
namespace core = twattila::rt_scene;
namespace feature = twattila::feature_settings;
namespace page = twattila::graphics_page;
using Setting = renodx::utils::settings::Setting;
using Levels = std::vector<int>;
using page::LEVEL_HIGH;
using page::LEVEL_LOW;
using page::LEVEL_MEDIUM;
using page::LEVEL_NONE;
using page::LEVEL_ULTRA;

static std::map<std::pair<std::string, std::string>, std::string> config;

extern "C" __declspec(dllexport) const char* const NAME = "Quality levels test";

extern "C" {
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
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
      if (tw_level_mutant == 0) std::printf("  line %d: %s\n", __LINE__, #condition);  \
      return false;                                                                    \
    }                                                                                  \
  } while (false)

constexpr uint32_t NVIDIA = 0x10DE;
constexpr uint32_t INTEL = 0x8086;
constexpr uint32_t AMD = 0x1002;
constexpr float DLSS = 5.f;
constexpr float FSR = 6.f;
constexpr float XESS = 7.f;
constexpr float NATIVE = 0.f;       // Upscaling Mode's places
constexpr float PERFORMANCE = 4.f;

constexpr const char* RR = "AntiAliasingRayReconstruction";
constexpr const char* EFFECTS = "AntiAliasingEffectsAtOutput";
constexpr const char* RESOLUTION = "RayTracedLightBounceResolution";
constexpr const char* REFLECTIONS = "RayTracedReflections";
constexpr const char* BALANCED = "RayTracedReuseBalanced";
constexpr const char* BOUNCES = "PathTracingBounces";
constexpr const char* SHADOWS = "RayTracedSunShadows";
constexpr const char* UPDATES = "RayTracedSharcUpdates";
constexpr const char* TORCHES = "RayTracedTorchQuality";
constexpr const char* LISTS = "RayTracedTorchLists";
constexpr const char* EXACT = "RayTracedNrdExact";
constexpr const char* FEWER = "RayTracedPathsByDlss";
constexpr const char* CAUSTICS = "WaterCaustics";
constexpr const char* JOINED = "RayTracedSharcDepth";  // the row that joins in the made-up newer table; no shipped table has it

// The add-on's own clears of Water Caustics saved at an old default, before the slot is read (addon.cpp, cut out by run.ps1).
constexpr bool ATTILA64 = true;
static void ClearSavedCaustics() {
#include "caustics_rows.hpp"
}

// The page of one start of the game on `vendor`'s card, the saved slot read as settings::Use does.
struct Game {
  feature::SssSliders shadows;
  feature::AaSliders aa;
  core::Sliders rays;
  float ssao_mode = 0.f;
  float strength = 0.f;
  float hierarchical = 1.f;
  float caustics = 0.f;
  std::vector<Setting*> settings;
  std::unique_ptr<bridge_api::Shared> block = std::make_unique<bridge_api::Shared>();

  explicit Game(uint32_t vendor, float method = DLSS) {
    bridge_api::gpu_vendor.store(vendor);
    bridge_api::bridge.shared = block.get();
    bridge_api::bridge.reconstructing = false;
    bridge_api::bridge.rr_refused = false;
    core::internal::unified_installed = true;
    page::level_state = {};
    feature::AppendSss(&settings, &shadows);
    feature::AppendAa(&settings, &aa, true, true);
    core::AppendSettings(&settings, &rays, &aa, true, true, feature::AA_SECTION, &strength);
    for (const auto& [key, binding, value] : {std::tuple{"ssao_mode", &ssao_mode, 1.f}, std::tuple{"light_bounce_strength", &strength, 0.f},
                                              std::tuple{"ssr_hierarchical", &hierarchical, 1.f}, std::tuple{CAUSTICS, &caustics, WATER_CAUSTICS_DEFAULT}}) {
      settings.push_back(new Setting{.key = key, .binding = binding, .default_value = value, .label = key, .section = feature::AA_SECTION});
    }
    page::Apply(&settings, {.aa = &aa, .sss = &shadows, .rt = &rays, .ssao_mode = &ssao_mode, .light_bounce_strength = &strength,
                            .ssr_hierarchical = &hierarchical, .has_amd_reflections = true,
                            .path_torches = true, .torch_di = true,
                            .unified = true, .nrd_exact = true, .quality_levels = true, .water_caustics_preset = WATER_CAUSTICS_DEFAULT,
                            .every_row = false});
    ClearSavedCaustics();
    renodx::utils::settings::settings = &settings;
    renodx::utils::settings::LoadSettings(renodx::utils::settings::GetCurrentPresetName());
    Set("AntiAliasing", method);
  }
  ~Game() { bridge_api::bridge.shared = nullptr; }
  Game(const Game&) = delete;
  Game& operator=(const Game&) = delete;

  [[nodiscard]] Setting* Row(const std::string& key) const {
    const auto found = std::ranges::find(settings, key, &Setting::key);
    if (found == settings.end()) {
      std::printf("no row %s\n", key.c_str());
      std::exit(2);
    }
    return *found;
  }
  [[nodiscard]] float Value(const std::string& key) const { return Row(key)->GetValue(); }
  void Set(const std::string& key, float value) const { Row(key)->Set(value)->Write(); }
  void Press(const std::string& label) const {
    for (const Setting* setting : settings) {
      if (setting->group == "page-presets" && setting->label == label) setting->on_change();
    }
  }
  // The row as ImGui draws it: `drawn_label` and `drawn_last` hold what it showed.
  [[nodiscard]] const Setting* Row() const { return Labelled("RT/PT Quality"); }
  [[nodiscard]] const Setting* Labelled(const std::string& label) const {
    return *std::ranges::find_if(settings, [&](const Setting* setting) { return setting->key.empty() && setting->label == label; });
  }
  void Move(int level) const;  // the player moves the row there
  [[nodiscard]] std::string Shown() const;
  // Every row's value: two ways to the same page are equal in all of them.
  [[nodiscard]] std::map<std::string, float> Values() const {
    std::map<std::string, float> values;
    for (const Setting* setting : settings) {
      if (!setting->key.empty() && setting->HasNumericValue()) values[setting->key] = setting->GetValue();
    }
    return values;
  }
};

static std::string drawn_label;
static int drawn_last = 0;
static int move_to = -1;
static double mouse = -1.;  // where a held mouse stands on the slider, a share of its width; below 0: not held

std::string Game::Shown() const {
  move_to = -1;
  Row()->on_draw();
  return drawn_label;
}

void Game::Move(int level) const {
  constexpr std::array<const char*, 5> NAMES = {"Custom", "Low", "Medium", "High", "Ultra"};
  const page::Bindings& b = *page::level_state.page;
  Levels places = page::OfferedLevels(b);
  if (const int current = page::CurrentLevel(b, places); current != LEVEL_NONE && std::ranges::find(places, current) == places.end()) {
    places.push_back(current);
    std::ranges::sort(places);
  }
  move_to = static_cast<int>(std::ranges::find(places, level) - places.begin());
  Row()->on_draw();
  if (Shown() != NAMES[level] && tw_level_mutant == 0) std::printf("  the row did not go to %s\n", NAMES[level]);
}

static const std::string SLOT_1 = "renodx-preset1";

static void Save() { renodx::utils::settings::SaveSettings(renodx::utils::settings::GetCurrentPresetName()); }
static void Forget(const char* key) { config.erase({renodx::utils::settings::GetCurrentPresetName(), key}); }

// A new file: the page's own revisions are in it, no slot is.
static void NewFile(uint32_t vendor) {
  config.clear();
  renodx::utils::settings::preset_index = 1;
  const Game first(vendor);
}

// ---------------------------------------------------------------------------------------------------------------- the tables
struct Wanted {
  const char* key;
  std::array<float, 4> values;  // Low, Medium, High, Ultra
};
constexpr std::array WANTED = std::to_array<Wanted>({
    {RR, {1.f, 1.f, 1.f, 1.f}},
    {RESOLUTION, {1.f, 0.f, 0.f, 0.f}},
    {EFFECTS, {1.f, 1.f, 1.f, 1.f}},
    {REFLECTIONS, {0.f, 1.f, 1.f, 1.f}},
    {BALANCED, {1.f, 1.f, 2.f, 2.f}},
    {BOUNCES, {0.f, 1.f, 1.f, 2.f}},
    {"PathTracedUnifiedQuality", {0.f, 1.f, 1.f, 2.f}},
    {UPDATES, {0.f, 0.f, 1.f, 2.f}},
    {TORCHES, {0.f, 0.f, 0.f, 4.f}},
    {EXACT, {0.f, 0.f, 0.f, 0.f}},
    {CAUSTICS, {0.f, 1.f, 1.f, 1.f}},
    {FEWER, {1.f, 0.f, 0.f, 0.f}},
});

static bool WhatIsWritten() {
  NewFile(NVIDIA);
  auto game = std::make_unique<Game>(NVIDIA);
  const auto& newest = page::LEVEL_TABLES.front();
  EXPECT(newest.rows.size() == WANTED.size());
  game->Press("RT/PT");
  for (const Wanted& wanted : WANTED) {
    EXPECT(std::ranges::any_of(newest.rows, [&](const page::LevelRow& row) { return row.key == wanted.key && row.values == wanted.values; }));
    EXPECT(std::ranges::any_of(game->settings, [&](const Setting* setting) { return setting->key == wanted.key; }));
    EXPECT(game->Value(wanted.key) == wanted.values[LEVEL_HIGH - 1]);  // the button is High
  }
  for (const int level : {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}) {
    game->Press("RT/PT");
    const auto before = game->Values();
    page::WriteLevel(*page::level_state.page, level);
    const auto after = game->Values();
    std::set<std::string> rows = {page::LEVEL_KEY, page::LEVEL_TABLE_KEY, page::LEVEL_REFLECTIONS_KEY, page::LEVEL_CAUSTICS_KEY, "ssr_hierarchical"};
    for (const Wanted& wanted : WANTED) {
      EXPECT(after.at(wanted.key) == wanted.values[level - 1]);
      rows.insert(wanted.key);
    }
    EXPECT(after.at(page::LEVEL_KEY) == static_cast<float>(level) && after.at(page::LEVEL_TABLE_KEY) == static_cast<float>(newest.number));
    // Nothing else moves: not the upscaler, its mode, DLSS Preset or a method.
    for (const auto& [key, value] : before) EXPECT(rows.contains(key) || after.at(key) == value);
    // The next start reads the same rows, and the helper is asked for the same bounces: 0 is a number like the others.
    const std::string shown = game->Shown();
    Save();
    game.reset();
    game = std::make_unique<Game>(NVIDIA);
    EXPECT(game->Values() == after && game->Shown() == shown);
    const core::Settings asked = core::SettingsOf(game->rays, game->aa, 1.f);
    EXPECT(asked.path_bounces == static_cast<uint32_t>(after.at(BOUNCES)));
    EXPECT(asked.sharc_records == (std::array{32768u, 32768u, 65536u, 0u}[level - 1]) && asked.torch_quality == (std::array{0u, 0u, 0u, 4u}[level - 1]));
  }
  return true;
}

// ---------------------------------------------------------------------------------------------------------------- G2
static bool WhatIsOffered() {
  enum class Traced : uint8_t { BUTTON, NO_CACHE, RAYS, RESTIR_PT, SUN_ALONE };
  struct State {
    uint32_t vendor;
    float method;
    float mode;
    Traced traced;
    Levels offered;
  };
  const std::array states = std::to_array<State>({
      {NVIDIA, DLSS, NATIVE, Traced::BUTTON, {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}},
      {NVIDIA, DLSS, PERFORMANCE, Traced::BUTTON, {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}},
      {NVIDIA, DLSS, NATIVE, Traced::NO_CACHE, {LEVEL_LOW, LEVEL_HIGH, LEVEL_ULTRA}},
      {AMD, FSR, NATIVE, Traced::NO_CACHE, {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}},
      // The Rays step's one ray fills and reads the light cache too: Radiance Cache Updates alone parts Medium from High.
      {NVIDIA, DLSS, NATIVE, Traced::RAYS, {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}},
      {NVIDIA, DLSS, NATIVE, Traced::RESTIR_PT, {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}},
      {AMD, FSR, NATIVE, Traced::BUTTON, {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}},
      {INTEL, XESS, NATIVE, Traced::BUTTON, {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}},
      {NVIDIA, FSR, NATIVE, Traced::BUTTON, {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}},
      {NVIDIA, DLSS, NATIVE, Traced::SUN_ALONE, {LEVEL_HIGH}},
      {NVIDIA, DLSS, PERFORMANCE, Traced::SUN_ALONE, {LEVEL_HIGH}},
      // The torches come with the ray-traced shadows: without Ray Reconstruction Torch Light Quality parts Ultra from High.
      {AMD, FSR, PERFORMANCE, Traced::SUN_ALONE, {LEVEL_HIGH, LEVEL_ULTRA}},
      {AMD, FSR, NATIVE, Traced::SUN_ALONE, {LEVEL_HIGH, LEVEL_ULTRA}},
  });
  for (const State& state : states) {
    NewFile(state.vendor);
    const Game game(state.vendor, state.method);
    game.Set("AntiAliasingDlssMode", state.mode);
    if (state.traced == Traced::SUN_ALONE) {
      game.Press("Reset");
      game.Set(SHADOWS, 1.f);
    } else {
      game.Press("RT/PT");
    }
    const page::Bindings& b = *page::level_state.page;
    if (state.traced == Traced::RESTIR_PT) page::ChooseGi(b, page::GI_UNIFIED);
    if (state.traced == Traced::RAYS) page::ChooseGi(b, page::GI_RAYS);
    if (state.traced == Traced::NO_CACHE) game.Set("RayTracedSharc", 0.f);
    EXPECT(page::OfferedLevels(b) == state.offered);
    // The answer is about the levels, not about today's rows: the same with Ray Reconstruction off by hand, and from Low, which shows
    // though it is not offered.
    game.Set(RR, 0.f);
    EXPECT(page::OfferedLevels(b) == state.offered);
    game.Set(RR, 1.f);
    page::WriteLevel(b, LEVEL_LOW);
    EXPECT(page::OfferedLevels(b) == state.offered && game.Shown() == "Low");
  }
  // The level in use shows, offered or not; with nothing ray-traced the row is grey, but at Low it is the way back.
  NewFile(NVIDIA);
  const Game game(NVIDIA);
  game.Press("Reset");
  EXPECT(!game.Row()->is_enabled() && game.Row()->is_visible() && game.Row()->tooltip.starts_with("Turn ray tracing on first"));
  game.Press("RT/PT");
  EXPECT(game.Row()->is_enabled() && game.Row()->is_visible() && game.Row()->tooltip.starts_with("How much"));
  game.Set("RayTracedSharc", 0.f);
  page::WriteLevel(*page::level_state.page, LEVEL_MEDIUM);
  EXPECT(game.Shown() == "Medium" && drawn_last == 3);
  game.Move(LEVEL_HIGH);
  EXPECT(game.Shown() == "High" && drawn_last == 2);
  // ReSTIR PT with the reflections from the screen: the light cache's update runs there too, so its row still parts Medium from High.
  game.Press("RT/PT");
  game.Set("RayTracedSharc", 1.f);
  page::ChooseGi(*page::level_state.page, page::GI_UNIFIED);
  page::ChooseReflections(page::REFLECTION_HIERARCHICAL);
  EXPECT(page::OfferedLevels(*page::level_state.page) == (Levels{LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}));
  // The page asks about other rows than the player's: no new choice, so a DLSS that was refused with his stays refused while it is drawn.
  game.Press("RT/PT");
  for (const float reconstruction : {1.f, 2.f}) {
    game.Set(RR, reconstruction);
    auto& refusal = bridge_api::bridge.dlss_refusal;
    refusal.refused = 0;
    feature::AaSettings(game.aa);  // the add-on's own call of each frame: the choice that is refused next
    refusal.refused = bridge_api::DLSS_REFUSED_FEATURE;
    page::OfferedLevels(*page::level_state.page);
    const bool stayed = refusal.refused != 0;
    refusal.refused = 0;
    refusal.ask_again = false;
    EXPECT(stayed);
  }
  return true;
}

// ---------------------------------------------------------------------------------------------------------------- G3
static bool WaysBack() {
  for (const uint32_t vendor : {NVIDIA, AMD}) {
    const float method = (vendor == NVIDIA ? DLSS : FSR);
    const auto after = [&](const std::vector<const char*>& steps) {
      NewFile(vendor);
      const Game game(vendor, method);
      for (const std::string step : steps) {
        if (step == "Low") {
          game.Move(LEVEL_LOW);
        } else if (step == "High") {
          game.Move(LEVEL_HIGH);
        } else {
          game.Press(step);
        }
      }
      return game.Values();
    };
    EXPECT(after({"RT/PT", "Low", "High"}) == after({"RT/PT"}));
    EXPECT(after({"RT/PT", "Low", "RT/PT"}) == after({"RT/PT"}));
    const auto high = after({"RT/PT"});
    const auto low = after({"RT/PT", "Low"});
    EXPECT(low != high);
    for (const auto& [key, value] : high) EXPECT(!key.starts_with("AntiAliasing") || low.at(key) == value);
    for (const char* button : {"Reset", "No RT/PT (Recommended)"}) {
      const auto back = after({"RT/PT", "Low", button});
      EXPECT(back == after({"RT/PT", button}) && back.at(page::LEVEL_KEY) == LEVEL_NONE);
      EXPECT(back.at(RR) == 1.f && back.at(EFFECTS) == 1.f);
    }
  }
  // RT/PT turns Ray Reconstruction on where the player had it off, and no button changes the model he picked.
  for (const float model : {0.f, 1.f, 2.f}) {
    NewFile(NVIDIA);
    const Game game(NVIDIA);
    game.Set(RR, model);
    for (const char* button : {"No RT/PT (Recommended)", "Reset"}) {
      game.Press(button);
      EXPECT(game.Value(RR) == model);
    }
    game.Press("RT/PT");
    EXPECT(game.Value(RR) == (model == 0.f ? 1.f : model));
    // Nor does a level: it only turns on what is off.
    for (const int level : {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_ULTRA, LEVEL_HIGH}) {
      game.Set(RR, model);
      game.Move(level);
      EXPECT(game.Value(RR) == (model == 0.f ? 1.f : model));
    }
  }
  // Path-Traced Torch Light is no part of a level: the player's own Off stays.
  {
    NewFile(NVIDIA);
    const Game game(NVIDIA);
    game.Press("RT/PT");
    EXPECT(game.Value("RayTracedTorchDi") == 1.f);
    game.Set("RayTracedTorchDi", 0.f);
    for (const int level : {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_ULTRA, LEVEL_HIGH}) {
      game.Move(level);
      EXPECT(game.Value("RayTracedTorchDi") == 0.f);
    }
  }
  // Water Caustics: Low takes them, a level above gives back the strength that Low took, also after a restart; off before Low, they stay
  // off. Above Low no level writes them.
  for (const float strength : {1.f, 0.4f, 0.f}) {
    for (const bool restart : {false, true}) {
      NewFile(NVIDIA);
      auto game = std::make_unique<Game>(NVIDIA);
      game->Press("RT/PT");
      game->Set(CAUSTICS, strength);
      for (const int level : {LEVEL_ULTRA, LEVEL_MEDIUM, LEVEL_HIGH}) {
        game->Move(level);
        EXPECT(game->Value(CAUSTICS) == strength);
      }
      game->Move(LEVEL_LOW);
      EXPECT(game->Value(CAUSTICS) == 0.f && game->Shown() == "Low");
      page::WriteLevel(*page::level_state.page, LEVEL_LOW);  // a second time: what it took is not forgotten
      if (restart) {
        Save();
        game.reset();
        game = std::make_unique<Game>(NVIDIA);
      }
      game->Move(LEVEL_MEDIUM);
      EXPECT(game->Value(CAUSTICS) == strength && game->Shown() == "Medium");
      // Turned on by hand at Low: a level above leaves them so, and Low takes that strength the next time.
      game->Move(LEVEL_LOW);
      game->Set(CAUSTICS, 0.3f);
      EXPECT(game->Shown() == "Custom");
      game->Move(LEVEL_MEDIUM);
      EXPECT(game->Value(CAUSTICS) == 0.3f && game->Shown() == "Medium");
      game->Move(LEVEL_LOW);
      EXPECT(game->Value(CAUSTICS) == 0.f);
      game->Move(LEVEL_HIGH);
      EXPECT(game->Value(CAUSTICS) == 0.3f && game->Shown() == "High");
    }
  }
  // On another maker's card Ray Reconstruction's row is never written.
  {
    NewFile(AMD);
    const Game game(AMD, FSR);
    game.Press("RT/PT");
    game.Set(RR, 1.f);
    for (const int level : {LEVEL_LOW, LEVEL_HIGH, LEVEL_LOW}) {
      game.Move(level);
      EXPECT(game.Value(RR) == 1.f);
    }
    game.Set(RR, 0.f);
    game.Move(LEVEL_HIGH);
    EXPECT(game.Value(RR) == 0.f);
  }
  // The player's own Off of Effects at Output Resolution: of the buttons only RT/PT puts it on.
  NewFile(NVIDIA);
  const Game game(NVIDIA);
  for (const char* button : {"Reset", "No RT/PT (Recommended)"}) {
    game.Press("Reset");
    game.Set(EFFECTS, 0.f);
    game.Press(button);
    EXPECT(game.Value(EFFECTS) == 0.f);
  }
  game.Press("RT/PT");
  EXPECT(game.Value(EFFECTS) == 1.f);
  // Low, No RT/PT, then a ray-traced method by hand: Ray Reconstruction is there.
  game.Move(LEVEL_LOW);
  EXPECT(game.Value(RR) == 1.f);
  game.Press("No RT/PT (Recommended)");
  game.Set(SHADOWS, 1.f);
  EXPECT(game.Value(RR) == 1.f);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------- G4
static bool WhatIsShown() {
  NewFile(NVIDIA);
  const Game game(NVIDIA);
  game.Press("RT/PT");
  EXPECT(game.Shown() == "High");
  // Both of Ray Reconstruction's steps are on; above Low the caustics are the player's, off too.
  game.Set(RR, 2.f);
  for (const float strength : {0.4f, 0.f, 1.f}) {
    game.Set(CAUSTICS, strength);
    EXPECT(game.Shown() == "High");
  }
  game.Move(LEVEL_LOW);
  // NVIDIA's reflections from the screen, not the game's.
  EXPECT(game.Shown() == "Low" && game.Value(REFLECTIONS) == 0.f && game.Value("ssr_hierarchical") == 1.f);
  for (const Wanted& wanted : WANTED) {
    if (std::string(wanted.key) == "PathTracedUnifiedQuality") continue;
    const float kept = game.Value(wanted.key);
    // 0 or 1, never 2: Ray Reconstruction's 1 and 2 are both on, and Effects at Output Resolution reads 2 as 1.
    game.Set(wanted.key, kept == 0.f ? 1.f : 0.f);
    EXPECT(game.Shown() == "Custom" && game.Value(page::LEVEL_KEY) == LEVEL_LOW);
    game.Set(wanted.key, kept);
    EXPECT(game.Shown() == "Low");
  }
  // Another upscaler and back: no row of Low is another one there.
  for (const float method : {FSR, XESS, DLSS}) {
    game.Set("AntiAliasing", method);
    EXPECT(game.Shown() == "Low");
  }
  // Path Tracing Bounces' 3 and 4 are no level's: Custom, and the helper is asked for them.
  for (const float bounces : {3.f, 4.f}) {
    const float kept = game.Value(BOUNCES);
    game.Set(BOUNCES, bounces);
    EXPECT(game.Shown() == "Custom" && game.Value(BOUNCES) == bounces);
    EXPECT(core::SettingsOf(game.rays, game.aa, 1.f).path_bounces == static_cast<uint32_t>(bounces));
    game.Set(BOUNCES, kept);
    EXPECT(game.Shown() == "Low");
  }
  // Without a level ever chosen NRD Exact Light says Custom too, where NRD cleans; under Ray Reconstruction it does nothing.
  {
    NewFile(NVIDIA);
    const Game other(NVIDIA);
    other.Press("RT/PT");
    other.Set(page::LEVEL_KEY, LEVEL_NONE);
    EXPECT(other.Shown() == "High");
    other.Set(EXACT, 1.f);
    EXPECT(other.Shown() == "High");
    bridge_api::bridge.rr_refused = true;
    EXPECT(other.Shown() == "Custom");
    other.Set(EXACT, 0.f);
    EXPECT(other.Shown() == "High");
  }
  // From a Low changed by hand up to High: the reflections are rays again, also with a restart between.
  for (const bool restart : {false, true}) {
    NewFile(NVIDIA);
    auto first = std::make_unique<Game>(NVIDIA);
    first->Press("RT/PT");
    first->Move(LEVEL_LOW);
    first->Set(BOUNCES, 2.f);
    EXPECT(first->Shown() == "Custom");
    Save();
    if (restart) {
      first.reset();
      first = std::make_unique<Game>(NVIDIA);
      page::RunLevelRule();
      EXPECT(first->Shown() == "Custom");
    }
    first->Move(LEVEL_HIGH);
    EXPECT(first->Value(REFLECTIONS) == 1.f && first->Value(RR) == 1.f && first->Value(EFFECTS) == 1.f && first->Value(CAUSTICS) == 1.f);
  }
  // Above Low the reflections' method is the player's, and Low and back leaves the one it did not take.
  {
    NewFile(NVIDIA);
    const Game other(NVIDIA);
    other.Press("RT/PT");
    page::ChooseReflections(page::REFLECTION_AMD);
    EXPECT(other.Shown() == "High");
    other.Move(LEVEL_ULTRA);
    EXPECT(other.Value(REFLECTIONS) == 0.f && other.Value("ssr_hierarchical") == 2.f && other.Shown() == "Ultra");
    other.Move(LEVEL_LOW);
    other.Move(LEVEL_HIGH);
    EXPECT(other.Value(REFLECTIONS) == 0.f && other.Value("ssr_hierarchical") == 2.f && other.Shown() == "High");
  }
  // A click on a level holds the mouse for some draws. From Custom, whose place goes with the first of them, it stays that level.
  for (const auto& [level, name] : {std::pair{LEVEL_LOW, "Low"}, std::pair{LEVEL_MEDIUM, "Medium"}, std::pair{LEVEL_HIGH, "High"}, std::pair{LEVEL_ULTRA, "Ultra"}}) {
    for (const double share : {0.05, 0.5, 0.95}) {
      NewFile(NVIDIA);
      const Game clicked(NVIDIA);
      clicked.Press("RT/PT");
      clicked.Set(BOUNCES, 0.f);
      EXPECT(clicked.Shown() == "Custom" && drawn_last == 4);
      mouse = (level - 1 + share) / 5.;
      for (int draw = 0; draw < 3; ++draw) clicked.Row()->on_draw();
      mouse = -1.;
      EXPECT(clicked.Shown() == name && clicked.Shown() == name && drawn_last == 3);
    }
  }
  // The rows changed under a held mouse (a slot read again): the spot stays High, no other level is written.
  {
    NewFile(NVIDIA);
    const Game changed(NVIDIA);
    changed.Press("RT/PT");
    EXPECT(changed.Shown() == "High" && drawn_last == 3);
    mouse = 0.65;  // the third of four places; of five it would be the fourth
    changed.Row()->on_draw();
    changed.Set(BOUNCES, 0.f);
    for (int draw = 0; draw < 2; ++draw) changed.Row()->on_draw();
    mouse = -1.;
    EXPECT(changed.Shown() == "High" && changed.Value(BOUNCES) == 1.f);
  }
  // Ray-traced sun shadows alone: no level is saved, High shows (the light cache's row stands at its own default, not High's, and does
  // nothing); Low leaves the game's reflections, High turns none on.
  NewFile(NVIDIA);
  const Game alone(NVIDIA);
  alone.Press("RT/PT");
  alone.Press("Reset");
  alone.Set(SHADOWS, 1.f);
  EXPECT(alone.Shown() == "High" && alone.Value(page::LEVEL_KEY) == LEVEL_NONE);
  page::WriteLevel(*page::level_state.page, LEVEL_LOW);  // not offered there
  EXPECT(alone.Shown() == "Low" && alone.Value(REFLECTIONS) == 0.f && alone.Value("ssr_hierarchical") == 0.f);
  // Nothing ray-traced left and nothing to bring back: grey, as at every other level.
  alone.Set(SHADOWS, 0.f);
  EXPECT(!alone.Row()->is_enabled());
  alone.Set(SHADOWS, 1.f);
  alone.Move(LEVEL_HIGH);
  EXPECT(alone.Shown() == "High" && alone.Value(REFLECTIONS) == 0.f && alone.Value("ssr_hierarchical") == 0.f);
  EXPECT(alone.Value(CAUSTICS) == 0.f);  // Reset's: Low took none
  // The same at a Low that took the reflections: the row is the way back to them.
  {
    NewFile(NVIDIA);
    const Game left(NVIDIA);
    const page::Bindings& b = *page::level_state.page;
    left.Press("RT/PT");
    left.Move(LEVEL_LOW);
    page::ChooseShadows(page::SHADOW_GAME);
    page::ChooseAo(b, page::AO_GAME);
    page::ChooseGi(b, page::GI_OFF);
    EXPECT(left.Row()->is_enabled() && left.Shown() == "Low");
    left.Move(LEVEL_HIGH);
    EXPECT(left.Shown() == "High" && left.Value(REFLECTIONS) == 1.f);
  }
  // Another maker's card has no Ray Reconstruction to compare.
  NewFile(AMD);
  const Game amd(AMD, FSR);
  amd.Press("RT/PT");
  amd.Set(RR, 0.f);
  EXPECT(amd.Shown() == "High" && amd.Value(RR) == 0.f);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------- G5
// Two made-up tables, 2 over 1: Low's Bounces (1 -> 2) and Effects (0 -> 1) changed and
// a row joined. Not the shipped numbers: those change.
static const std::vector<page::LevelRow> OLDER = {
    {RR, {1.f, 1.f, 1.f, 1.f}}, {EFFECTS, {0.f, 1.f, 1.f, 1.f}}, {REFLECTIONS, {0.f, 1.f, 1.f, 1.f}}, {BALANCED, {1.f, 1.f, 2.f, 2.f}}, {BOUNCES, {1.f, 1.f, 1.f, 2.f}}};
static const std::vector<page::LevelRow> NEWER = {
    {RR, {1.f, 1.f, 1.f, 1.f}}, {EFFECTS, {1.f, 1.f, 1.f, 1.f}}, {REFLECTIONS, {0.f, 1.f, 1.f, 1.f}}, {BALANCED, {1.f, 1.f, 2.f, 2.f}}, {BOUNCES, {2.f, 1.f, 1.f, 2.f}},
    {JOINED, {1.f, 1.f, 1.f, 0.f}}};

static bool SavedLevels() {
  const std::vector<page::LevelTable> old_build = {page::LevelTable{.number = 1, .rows = OLDER}};
  const std::vector<page::LevelTable> new_build = {page::LevelTable{.number = 2, .rows = NEWER}, page::LevelTable{.number = 1, .rows = OLDER}};
  const auto shipped = page::LEVEL_TABLES;
  struct Restore {
    const std::vector<page::LevelTable>& tables;
    ~Restore() {
      page::LEVEL_TABLES = tables;
      renodx::utils::settings::preset_index = 1;
    }
  } restore{shipped};
  // The shipped tables: a slot saved by a build without the levels, RT/PT pressed, is High and gets the row that is new; a file that names
  // that row keeps it. Every file names Water Caustics: whatever they stand at is the player's and holds nothing up.
  for (const auto& [caustics, named] : {std::pair{1.f, false}, std::pair{1.f, true}, std::pair{0.3f, false}, std::pair{0.f, false}}) {
    NewFile(NVIDIA);
    {
      const Game game(NVIDIA);
      game.Press("RT/PT");
      game.Set(CAUSTICS, caustics);
      game.Set(UPDATES, 2.f);
      Save();
    }
    // (Such a build has neither Torch Light Quality nor NRD Exact Light nor Fewer Rays by DLSS Mode.)
    for (const char* key : {page::LEVEL_KEY, page::LEVEL_TABLE_KEY, page::LEVEL_CAUSTICS_KEY, TORCHES, EXACT, FEWER}) Forget(key);
    if (!named) Forget(UPDATES);
    const Game game(NVIDIA);
    page::RunLevelRule();
    EXPECT(game.Value(page::LEVEL_KEY) == (named ? LEVEL_NONE : LEVEL_HIGH) && game.Value(UPDATES) == (named ? 2.f : 1.f));
    EXPECT(game.Value(page::LEVEL_TABLE_KEY) == static_cast<float>(shipped.front().number) && game.Shown() == (named ? "Custom" : "High"));
    EXPECT(game.Value(CAUSTICS) == caustics);
  }
  // A Low with Ray Reconstruction off in the file: Custom, and nothing is written.
  {
    NewFile(NVIDIA);
    {
      const Game game(NVIDIA);
      game.Press("RT/PT");
      game.Move(LEVEL_LOW);
      game.Set(RR, 0.f);
      Save();
    }
    const Game game(NVIDIA);
    const auto before = game.Values();
    page::RunLevelRule();
    EXPECT(game.Values() == before && game.Value(RR) == 0.f && game.Value(page::LEVEL_KEY) == LEVEL_LOW && game.Shown() == "Custom");
  }
  // A start of the old build that ends with a saved slot; `joined`: that build knew no such row.
  const auto old_start = [&](const auto& steps) {
    page::LEVEL_TABLES = old_build;
    NewFile(NVIDIA);
    const Game game(NVIDIA);
    steps(game);
    Save();
    Forget(JOINED);
  };
  const auto new_start = [&](uint32_t vendor = NVIDIA) {
    page::LEVEL_TABLES = new_build;
    auto game = std::make_unique<Game>(vendor);
    page::RunLevelRule();
    return game;
  };
  const auto level = [](const Game& game) { return std::pair{static_cast<int>(game.Value(page::LEVEL_KEY)), static_cast<int>(game.Value(page::LEVEL_TABLE_KEY))}; };
  const auto no_key = [] {
    Forget(page::LEVEL_KEY);
    Forget(page::LEVEL_TABLE_KEY);
  };
  const auto rt_pt = [](const Game& game) { game.Press("RT/PT"); };
  const auto low = [](const Game& game) {
    game.Press("RT/PT");
    game.Move(LEVEL_LOW);
  };

  // A saved Low follows its new rows; once.
  old_start(low);
  {
    const auto game = new_start();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_LOW, 2}) && game->Value(BOUNCES) == 2.f && game->Value(EFFECTS) == 1.f && game->Value(JOINED) == 1.f);
    EXPECT(game->Shown() == "Low");
    game->Set(BOUNCES, 1.f);
    page::RunLevelRule();
    EXPECT(game->Value(BOUNCES) == 1.f && game->Shown() == "Custom");
  }
  // One row by hand: nothing is written, the number stays.
  old_start([&](const Game& game) {
    low(game);
    game.Set(BALANCED, 2.f);
  });
  {
    const auto game = new_start();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_LOW, 1}) && game->Value(BALANCED) == 2.f && game->Value(BOUNCES) == 1.f && game->Value(JOINED) == 0.f);
    EXPECT(game->Shown() == "Custom");
  }
  // A settings file that names the joined row, at its default too: it stays.
  old_start(low);
  config[{SLOT_1, JOINED}] = "0";
  {
    const auto game = new_start();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_LOW, 1}) && game->Value(JOINED) == 0.f && game->Value(BOUNCES) == 1.f);
  }
  // The same row, had it stood before it joined: every saved slot names it. At its default the level follows, moved by hand it stays.
  std::vector<page::LevelRow> with_stood = NEWER;
  with_stood.back().stood = true;
  const std::vector<page::LevelTable> stood_build = {page::LevelTable{.number = 2, .rows = with_stood}, new_build.back()};
  for (const bool by_hand : {false, true}) {
    old_start(low);
    config[{SLOT_1, JOINED}] = (by_hand ? "1" : "0");
    page::LEVEL_TABLES = stood_build;
    const Game game(NVIDIA);
    page::RunLevelRule();
    EXPECT(level(game) == (std::pair<int, int>{LEVEL_LOW, by_hand ? 1 : 2}) && game.Value(JOINED) == 1.f);
    EXPECT(game.Value(BOUNCES) == (by_hand ? 1.f : 2.f) && game.Shown() == (by_hand ? "Custom" : "Low"));
  }
  // RT/PT saved before there were levels: High, with the row.
  old_start(rt_pt);
  no_key();
  config[{SLOT_1, JOINED}] = "0";
  {
    page::LEVEL_TABLES = stood_build;
    const Game game(NVIDIA);
    page::RunLevelRule();
    EXPECT(level(game) == (std::pair<int, int>{LEVEL_HIGH, 2}) && game.Value(JOINED) == 1.f && game.Shown() == "High");
  }
  // An older number whose rows fit the newest table: only the number.
  old_start(rt_pt);
  config[{SLOT_1, JOINED}] = "1";
  {
    const auto game = new_start();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_HIGH, 2}) && game->Shown() == "High");
  }
  // A later build's number, its rows as this build's or not: nothing is written.
  for (const float bounces : {1.f, 2.f}) {
    old_start([&](const Game& game) {
      game.Press("RT/PT");
      game.Set(BOUNCES, bounces);
    });
    config[{SLOT_1, page::LEVEL_TABLE_KEY}] = "7";
    config[{SLOT_1, JOINED}] = "1";
    const auto game = new_start();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_HIGH, 7}) && game->Value(BOUNCES) == bounces);
  }

  // No key yet. RT/PT's rows: High, then its new ones.
  old_start(rt_pt);
  no_key();
  {
    const auto game = new_start();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_HIGH, 2}) && game->Value(JOINED) == 1.f && game->Shown() == "High");
  }
  // The newest table's High already: the same without a row written.
  config[{SLOT_1, JOINED}] = "1";
  {
    const auto game = new_start();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_HIGH, 2}) && game->Value(JOINED) == 1.f);
  }
  // The file names the joined row: no level, and it stays.
  config[{SLOT_1, JOINED}] = "0";
  {
    const auto game = new_start();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_NONE, 2}) && game->Value(JOINED) == 0.f);
  }
  // RT/PT with Basic by hand: no level, not Medium.
  old_start([&](const Game& game) {
    game.Press("RT/PT");
    game.Set(BALANCED, 1.f);
  });
  no_key();
  {
    const auto game = new_start();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_NONE, 2}) && game->Value(BALANCED) == 1.f && game->Value(JOINED) == 0.f);
    // The number is there: rows set by hand as the old High are not taken for it at the next start.
    game->Set(BALANCED, 2.f);
    Save();
    Forget(JOINED);
  }
  {
    const auto game = new_start();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_NONE, 2}) && game->Value(JOINED) == 0.f);
  }
  // Ray-traced sun shadows alone, and No RT/PT, both with Ray Reconstruction left on: High's rows but not its methods.
  for (const float sun : {1.f, 0.f}) {
    old_start([&](const Game& game) {
      game.Press("RT/PT");
      game.Press("No RT/PT (Recommended)");
      game.Set(SHADOWS, sun);
    });
    no_key();
    const auto game = new_start();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_NONE, 2}) && game->Value(JOINED) == 0.f);
  }
  // Another maker's card, nothing ray-traced.
  old_start([](const Game& game) { game.Press("Reset"); });
  no_key();
  {
    const auto game = new_start(AMD);
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_NONE, 2}) && game->Value(JOINED) == 0.f);
  }

  // The card's maker is not known yet: nothing happens, then the rule runs, once.
  old_start(low);
  {
    const auto game = new_start(0u);
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_LOW, 1}) && game->Value(BOUNCES) == 1.f && page::level_state.rule_due);
    bridge_api::gpu_vendor.store(NVIDIA);
    page::RunLevelRule();
    EXPECT(level(*game) == (std::pair<int, int>{LEVEL_LOW, 2}) && game->Value(BOUNCES) == 2.f && !page::level_state.rule_due);
  }
  // Two slots, there and back; in slot Off nothing.
  old_start(low);
  const auto to_slot = [](int slot) {
    renodx::utils::settings::preset_index = slot;
    if (slot != 0) renodx::utils::settings::LoadSettings(renodx::utils::settings::GetCurrentPresetName());
    page::level_state.rule_due = true;
  };
  renodx::utils::settings::preset_index = 2;
  {
    page::LEVEL_TABLES = old_build;
    const Game game(NVIDIA);
    game.Press("RT/PT");
    Save();
    Forget(JOINED);
  }
  renodx::utils::settings::preset_index = 1;
  {
    const auto game = new_start();
    for (int round = 0; round < 2; ++round) {
      EXPECT(level(*game) == (std::pair<int, int>{LEVEL_LOW, 2}) && game->Value(BOUNCES) == 2.f && game->Value(REFLECTIONS) == 0.f);
      to_slot(2);
      page::RunLevelRule();
      EXPECT(level(*game) == (std::pair<int, int>{LEVEL_HIGH, 2}) && game->Value(BOUNCES) == 1.f && game->Value(REFLECTIONS) == 1.f);
      to_slot(1);
      const auto loaded = level(*game);
      renodx::utils::settings::preset_index = 0;
      page::RunLevelRule();
      EXPECT(level(*game) == loaded && loaded.second == 1);
      renodx::utils::settings::preset_index = 1;
      page::RunLevelRule();
    }
  }
  return true;
}

// ---------------------------------------------------------------------------------------------------------------- G6
static bool RestirPt() {
  NewFile(NVIDIA);
  const Game game(NVIDIA);
  const page::Bindings& b = *page::level_state.page;
  game.Press("RT/PT");
  page::ChooseGi(b, page::GI_UNIFIED);
  game.Move(LEVEL_LOW);
  EXPECT(game.Value(RR) == 1.f && game.Value("PathTracedUnifiedQuality") == 0.f && game.Shown() == "Low");
  game.Move(LEVEL_HIGH);
  EXPECT(game.Value(RR) == 1.f && game.Value("PathTracedUnifiedQuality") == 1.f && game.Shown() == "High");
  // Torch Light Quality: ReSTIR PT's torches are RTXDI's always; in the hybrid they are where NVIDIA's NRD cleans them, whatever their look.
  // Torch Lists: for NVIDIA's NEE-AT, which lights the torches wherever RTXDI does not. No level writes it.
  EXPECT(game.Value(TORCHES) == 0.f && game.Row(TORCHES)->is_enabled());
  EXPECT(game.Value(LISTS) == 0.f && !game.Row(LISTS)->is_enabled() && core::SettingsOf(game.rays, game.aa, 1.f).torch_lists == 0u);
  game.Set(LISTS, 2.f);
  EXPECT(game.Shown() == "High" && core::SettingsOf(game.rays, game.aa, 1.f).torch_lists == 2u);
  game.Move(LEVEL_ULTRA);
  EXPECT(game.Value(LISTS) == 2.f);
  EXPECT(game.Value(TORCHES) == 4.f && game.Shown() == "Ultra" && core::SettingsOf(game.rays, game.aa, 1.f).torch_quality == 4u);
  game.Press("RT/PT");
  EXPECT(game.Value(TORCHES) == 0.f && game.Shown() == "High" && !game.Row(TORCHES)->is_enabled());
  game.Set("RayTracedTorchDi", 0.f);
  EXPECT(!game.Row(LISTS)->is_enabled());
  game.Set("RayTracedTorchDi", 1.f);
  for (const int gi : {page::GI_PATHS, page::GI_UNIFIED}) {
    page::ChooseGi(b, gi);
    for (const float look : {0.f, 1.f}) {
      for (const float reconstructs : {0.f, 1.f}) {
        game.Set("RayTracedTorchLight", look);
        game.Set(RR, reconstructs);
        EXPECT(game.Row(TORCHES)->is_enabled() == (gi == page::GI_UNIFIED || reconstructs == 0.f));
        EXPECT(game.Row(LISTS)->is_enabled() == (gi == page::GI_PATHS && reconstructs == 1.f));
      }
    }
  }
  game.Press("RT/PT");
  // Low first, then ReSTIR PT by hand, or the other way round: the same page.
  page::ChooseGi(b, page::GI_PATHS);
  game.Move(LEVEL_LOW);
  page::ChooseGi(b, page::GI_UNIFIED);
  const auto low_first = game.Values();
  EXPECT(game.Value(RR) == 1.f && game.Shown() == "Low");
  game.Press("RT/PT");
  page::ChooseGi(b, page::GI_UNIFIED);
  game.Move(LEVEL_LOW);
  EXPECT(game.Values() == low_first && game.Shown() == "Low");
  return true;
}

// ---------------------------------------------------------------------------------------------------------------- G7
static bool ScriptsWord() {
  // As test_hooks.hpp Change writes a key: the value, on_change, then the binding.
  const auto after = [](bool script) {
    NewFile(NVIDIA);
    const Game game(NVIDIA);
    game.Press("RT/PT");
    for (const int level : {LEVEL_LOW, LEVEL_ULTRA}) {
      if (script) {
        Setting* row = game.Row(page::LEVEL_KEY);
        row->Set(static_cast<float>(level));
        row->on_change();
        row->Write();
      } else {
        game.Move(level);
      }
    }
    return game.Values();
  };
  const auto moved = after(false);
  EXPECT(moved.at(page::LEVEL_KEY) == LEVEL_ULTRA && moved.at(BOUNCES) == 2.f && moved.at(REFLECTIONS) == 1.f);
  EXPECT(after(true) == moved);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------- G8
static bool SavedAtOldDefaults() {
  constexpr std::array<const char*, 3> SLOTS = {"renodx-preset1", "renodx-preset2", "renodx-preset3"};
  // The rows as the next start reads them, the same in every slot.
  const auto stands = [&](const char* key, float value) {
    const Game game(NVIDIA);
    return std::ranges::all_of(SLOTS, [&](const char* slot) {
      renodx::utils::settings::LoadSettings(slot);
      return game.Value(key) == value;
    });
  };
  config.clear();
  renodx::utils::settings::preset_index = 1;
  EXPECT(stands(RR, 1.f));  // a new player
  EXPECT(stands(CAUSTICS, 1.f));
  struct Case {
    const char* key;
    float saved;
    float wanted;
    const char* revision_key = nullptr;  // null: a released build's file, else a later build's, at revision 1
  };
  for (const Case& cell : {
           // Ray Reconstruction's list was Off, NVIDIA's, D, E, F until its revision 1.
           Case{RR, 0.f, 1.f}, Case{RR, 1.f, 1.f}, Case{RR, 2.f, 1.f}, Case{RR, 3.f, 1.f}, Case{RR, 4.f, 2.f},
           Case{RR, 0.f, 1.f, "RayReconstructionRevision"}, Case{RR, 1.f, 1.f, "RayReconstructionRevision"}, Case{RR, 2.f, 2.f, "RayReconstructionRevision"},
           Case{CAUSTICS, 1.f, 1.f}, Case{CAUSTICS, 0.5f, 1.f}, Case{CAUSTICS, 0.f, 0.f}, Case{CAUSTICS, 0.3f, 0.3f},
           Case{CAUSTICS, 0.5f, 1.f, "WaterCausticsRevision"}, Case{CAUSTICS, 0.f, 0.f, "WaterCausticsRevision"},
       }) {
    config.clear();
    if (cell.revision_key != nullptr) config[{renodx::utils::settings::global_name, cell.revision_key}] = "1";
    for (const char* slot : SLOTS) config[{slot, cell.key}] = std::to_string(cell.saved);
    const bool moved = stands(cell.key, cell.wanted);
    if (!moved && tw_level_mutant == 0) std::printf("  %s saved at %g (%s)\n", cell.key, cell.saved, cell.revision_key == nullptr ? "released" : "revision 1");
    EXPECT(moved);
    // The old default chosen since: a choice.
    const float chosen = (std::string_view(cell.key) == CAUSTICS ? 0.5f : 0.f);
    for (const char* slot : SLOTS) config[{slot, cell.key}] = std::to_string(chosen);
    EXPECT(stands(cell.key, chosen));
  }
  return true;
}

// ---------------------------------------------------------------------------------------------------------------- G9
static bool OnlyWithRays() {
  NewFile(NVIDIA);
  const Game game(NVIDIA);
  // As the add-on asks at each present (addon.cpp OnPresent): the rows, then what rt_scene makes of them.
  const auto runs = [&game] {
    auto settings = feature::AaSettings(game.aa);
    core::Configure(core::SettingsOf(game.rays, game.aa, game.strength), &settings);
    return settings.ray_reconstruction;
  };
  EXPECT(game.Value(RR) == 1.f && !runs());
  for (const char* row : {SHADOWS, REFLECTIONS, "RayTracedAmbientOcclusion"}) {
    game.Set(row, 1.f);
    EXPECT(runs());
    game.Set(row, 0.f);
    EXPECT(!runs());
  }
  game.Press("RT/PT");
  EXPECT(runs());
  game.Set("AntiAliasing", FSR);
  EXPECT(!runs());
  game.Set("AntiAliasing", DLSS);
  for (const char* button : {"No RT/PT (Recommended)", "Reset"}) {
    game.Press(button);
    EXPECT(game.Value(RR) == 1.f && !runs());
  }
  // DLSS's modes by the sizes of the model that runs: NGX has none for Balanced, and Ray Reconstruction has not answered.
  auto& shared = *game.block;
  const uint64_t display = twattila::anti_aliasing::internal::display_size.exchange((uint64_t{3840} << 32) | 2160u);
  shared.render_sizes_output_width = 3840;
  shared.render_sizes_output_height = 2160;
  shared.render_sizes_known = 1u << bridge_api::RENDER_SIZES_DLSS;
  for (auto& size : shared.render_sizes[bridge_api::RENDER_SIZES_DLSS]) size = {.width = 1920, .height = 1080};
  shared.render_sizes[bridge_api::RENDER_SIZES_DLSS][bridge_api::RENDER_SIZES_BALANCED] = {};
  constexpr size_t BALANCED_MODE = 3;
  const bool resting = feature::OffersMode(game.aa, BALANCED_MODE);
  bridge_api::bridge.reconstructing = true;
  const bool running = feature::OffersMode(game.aa, BALANCED_MODE);
  bridge_api::bridge.reconstructing = false;
  twattila::anti_aliasing::internal::display_size.store(display);
  EXPECT(!resting && running);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------- G10
// The divisor of the bounce's texels, as the add-on makes it at each present.
static float BounceDivisor(const Game& game) {
  auto settings = feature::AaSettings(game.aa);
  core::Configure(core::SettingsOf(game.rays, game.aa, game.strength), &settings);
  return twattila::light_bounce::internal::runtime.settings.scale;
}

static bool BounceSize() {
  struct Card {
    uint32_t vendor;
    float method;
    bool refused;  // Ray Reconstruction, by the helper
    float at_low;
  };
  std::atomic<float>& share = twattila::frame_history::effect_share;
  const float share_before = share.load();
  const auto restore = std::unique_ptr<std::atomic<float>, std::function<void(std::atomic<float>*)>>(&share, [&](std::atomic<float>* kept) { kept->store(share_before); });
  for (const Card& card : {Card{AMD, FSR, false, 2.f}, Card{INTEL, XESS, false, 2.f}, Card{NVIDIA, FSR, false, 2.f}, Card{NVIDIA, DLSS, true, 2.f},
                           Card{NVIDIA, DLSS, false, 1.f}}) {
    NewFile(card.vendor);
    const Game game(card.vendor, card.method);
    bridge_api::bridge.rr_refused = card.refused;
    game.Press("RT/PT");
    for (const float shown : {1.f, 2.f / 3.f, 1.f / 2.f, 1.f / 3.f}) {
      share.store(shown);
      for (const int level : {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}) {
        page::WriteLevel(*page::level_state.page, level);
        EXPECT(BounceDivisor(game) == (level == LEVEL_LOW ? card.at_low : 1.f));
      }
      game.Set(RESOLUTION, 2.f);  // the player's own Quarter
      EXPECT(BounceDivisor(game) == (card.at_low == 1.f ? 1.f : 4.f));
    }
  }
  // Another upscaler at Low and back, without a press.
  NewFile(NVIDIA);
  const Game game(NVIDIA);
  game.Press("RT/PT");
  game.Move(LEVEL_LOW);
  share.store(1.f / 2.f);
  for (const auto& [method, divisor] : {std::pair{DLSS, 1.f}, std::pair{FSR, 2.f}, std::pair{DLSS, 1.f}}) {
    game.Set("AntiAliasing", method);
    EXPECT(BounceDivisor(game) == divisor && game.Shown() == "Low");
  }
  return true;
}

// ---------------------------------------------------------------------------------------------------------------- G11
static bool AutoLevel() {
  constexpr std::array<const char*, 5> NAMES = {"Custom", "Low", "Medium", "High", "Ultra"};
  NewFile(NVIDIA);
  const Game game(NVIDIA);
  const Setting* button = game.Labelled("Auto RT/PT Quality");
  // It stands under the slider.
  EXPECT(std::ranges::find(game.settings, button) == std::ranges::find(game.settings, game.Row()) + 1);
  // Greyed, and a press changes nothing.
  const auto rests = [&] {
    if (button->is_enabled() || !button->is_visible() || button->tooltip != "Known a moment after ray tracing has started.") return false;
    const auto before = game.Values();
    button->on_change();
    return game.Values() == before;
  };
  game.Set("AntiAliasingDlssMode", PERFORMANCE);
  game.Set("AntiAliasingDlaaPreset", 1.f);
  game.Set(RR, 2.f);
  game.block->rt_volume_auto = LEVEL_HIGH;
  game.Press("Reset");
  EXPECT(rests());  // nothing ray-traced
  game.Press("RT/PT");
  for (const uint32_t word : {0u, 5u}) {  // not known yet; a later helper's
    game.block->rt_volume_auto = word;
    EXPECT(rests());
  }
  for (const int level : {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}) {
    game.Press("RT/PT");
    game.Move(level);
    const auto moved = game.Values();
    game.Press("RT/PT");
    const auto before = game.Values();
    game.block->rt_volume_auto = static_cast<uint32_t>(level);
    EXPECT(button->is_enabled() && button->is_visible());
    EXPECT(button->tooltip == std::string("Sets the level RTX Remix picks for a card like yours: ") + NAMES[level] + ".");
    button->on_change();
    const auto after = game.Values();
    EXPECT(after == moved && game.Shown() == NAMES[level]);
    // The upscaler, its mode, DLSS Preset and the model are the player's.
    for (const auto& [key, value] : before) EXPECT(!key.starts_with("AntiAliasing") || after.at(key) == value);
    EXPECT(after.at(RR) == 2.f);
  }
  bridge_api::bridge.shared = nullptr;  // no helper
  EXPECT(rests());
  return true;
}

// The occlusion of the screen's reflections has no setting: traced while the paths bring the sky, whatever is saved.
static bool ReflectionOcclusion() {
  static constexpr std::array<uint8_t, 1> ANY_COPY = {};
  for (const uint32_t vendor : {NVIDIA, AMD, INTEL}) {
    NewFile(vendor);
    const Game game(vendor);
    for (const char* const key : {"PathTracedReflectionOcclusion", "RayTracedSpecularOcclusion"}) {
      EXPECT(std::ranges::find(game.settings, std::string(key), &Setting::key) == game.settings.end());
    }
  }
  const auto cube = core::internal::ambient_cube;
  const auto copy = std::exchange(core::internal::host.environment_copy, std::span<const uint8_t>(ANY_COPY));
  const bool ready = core::internal::whole_ready.load();
  const bool passed = [] {
    for (const float traced : {0.f, 1.f, 2.f}) {  // Off or GT-VBGI, Rays, ReSTIR GI
      for (const float unified : {0.f, 1.f}) {
        for (const float rays_reflect : {0.f, 1.f}) {
          for (const float method : {0.f, DLSS, FSR}) {
            for (const bool knows_cube : {false, true}) {
              for (const bool whole : {false, true}) {
                for (const float saved : {0.f, 1.f}) {
                  core::internal::ambient_cube = (knows_cube ? 1u : 0u);
                  core::internal::whole_ready.store(whole);
                  // Beside it the sun's shadows and an ambient occlusion by rays, which bring no sky.
                  const core::Settings asked = core::SettingsOf({.sun_shadows = 1.f, .unified = unified, .ambient_occlusion = 1.f, .light_bounce = traced,
                                                                 .reflections = rays_reflect, .specular_occlusion = saved}, {.method = method}, 1.f);
                  EXPECT(asked.specular_occlusion == (traced != 0.f && method != 0.f && knows_cube && !(rays_reflect != 0.f && whole)));
                }
              }
            }
          }
        }
      }
    }
    return true;
  }();
  core::internal::ambient_cube = cube;
  core::internal::host.environment_copy = copy;
  core::internal::whole_ready.store(ready);
  return passed;
}

// ---------------------------------------------------------------------------------------------------------------- G12
// A file of the version before, where Balanced ReSTIR Light had a step Off (R-3741). The levels keep their names over the clear of that step, and
// where the row was at it, High and Ultra are themselves again.
static bool LightReuseCleared() {
  const auto next_start = [](uint32_t vendor, float method) {
    config.erase({renodx::utils::settings::global_name, "LightReuseRevision"});
    auto game = std::make_unique<Game>(vendor, method);
    page::RunLevelRule();
    return game;
  };
  bool right = true;
  for (const auto& [vendor, method] : {std::pair{NVIDIA, DLSS}, std::pair{AMD, FSR}}) {
    for (const int level : {LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA}) {
      NewFile(vendor);
      std::map<std::string, float> values;
      std::string name;
      {
        const Game game(vendor, method);
        game.Press("RT/PT");
        game.Move(level);
        values = game.Values();
        name = game.Shown();
        Save();
      }
      {
        const auto game = next_start(vendor, method);
        EXPECT(game->Values() == values && game->Shown() == name && name != "Custom");
      }
      // The step that is gone: the default, which is High's and Ultra's own.
      config[{SLOT_1, BALANCED}] = "0";
      const auto game = next_start(vendor, method);
      const bool cleared = game->Value(BALANCED) == 2.f && (level < LEVEL_HIGH || game->Shown() == name);
      if (!cleared && tw_level_mutant == 0) {
        std::printf("  %s, %s, Balanced ReSTIR Light saved at 0: it stands at %g, the level reads %s\n", vendor == NVIDIA ? "NVIDIA" : "AMD", name.c_str(),
                    game->Value(BALANCED), game->Shown().c_str());
      }
      right = right && cleared;
    }
  }
  return right;
}

// ---------------------------------------------------------------------------------------------------------------- G14
static bool TorchSteps() {
  using twattila::dlaa_helper::DiPreset;
  struct Step {
    const char* label;
    const DiPreset& hers;
  };
  constexpr std::array STEPS = std::to_array<Step>({{"Standard", twattila::dlaa_helper::TORCHES_ONLY},
                                                    {"Fast", twattila::dlaa_helper::FULLSAMPLE_FAST},
                                                    {"Medium", twattila::dlaa_helper::FULLSAMPLE_MEDIUM},
                                                    {"Unbiased", twattila::dlaa_helper::FULLSAMPLE_UNBIASED},
                                                    {"Ultra", twattila::dlaa_helper::FULLSAMPLE_ULTRA}});
  NewFile(NVIDIA);
  EXPECT(Game(NVIDIA).Value(TORCHES) == 0.f);
  for (size_t step = 0; step < STEPS.size(); ++step) {
    {
      const Game game(NVIDIA);
      game.Set(TORCHES, static_cast<float>(step));
      Save();
    }
    if (tw_level_mutant == 65) Forget(TORCHES);
    const Game game(NVIDIA);
    const Setting* row = game.Row(TORCHES);
    EXPECT(row->GetValue() == static_cast<float>(step) && row->labels.size() == STEPS.size() && row->labels[step] == STEPS[step].label);
    const uint32_t asked = core::SettingsOf(game.rays, game.aa, 1.f).torch_quality;
    const DiPreset runs = TorchPreset(static_cast<twattila::dlaa_helper::TorchQuality>(asked), true);
    const DiPreset& hers = STEPS[step].hers;
    EXPECT(asked == step && runs.torch_tries == hers.torch_tries && runs.history_test == hers.history_test && runs.neighbours == hers.neighbours
           && runs.boost_neighbours == hers.boost_neighbours && runs.neighbour_test == hers.neighbour_test && runs.flicker_filter == hers.flicker_filter
           && runs.reuse_final_ray == hers.reuse_final_ray && runs.drop_blocked_light == hers.drop_blocked_light);
  }
  return true;
}

struct Gate {
  const char* name;
  bool (*passes)();
};
static constexpr std::array GATES = std::to_array<Gate>({
    {"G1 what is written", WhatIsWritten},
    {"G2 what is offered", WhatIsOffered},
    {"G3 the ways back", WaysBack},
    {"G4 what is shown", WhatIsShown},
    {"G5 saved levels", SavedLevels},
    {"G6 ReSTIR PT", RestirPt},
    {"G7 a script's word", ScriptsWord},
    {"G8 saved at an old default", SavedAtOldDefaults},
    {"G9 only with rays", OnlyWithRays},
    {"G10 the bounce's size", BounceSize},
    {"G11 Auto", AutoLevel},
    {"G13 the reflections' occlusion", ReflectionOcclusion},
    {"G12 the light reuse's step that is gone", LightReuseCleared},
    {"G14 the torches' steps", TorchSteps},
});
// The torches' planted faults find their gate by its function: gates of other branches may stand before it.
static constexpr size_t TORCH_GATE = std::ranges::find(GATES, &TorchSteps, &Gate::passes) - GATES.begin();
static_assert(TORCH_GATE < GATES.size());

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  static imgui_function_table drawn = {};
  drawn.PushStyleColor2 = [](ImGuiCol, const ImVec4&) {};
  drawn.PopStyleColor = [](int) {};
  drawn.TreeNodeEx = [](const char*, ImGuiTreeNodeFlags) { return true; };
  drawn.SliderInt = [](const char*, int* value, int, int last, const char* format, ImGuiSliderFlags) {
    drawn_label = format;
    drawn_last = last;
    // As ImGui's own: a held mouse sets the place at every draw (imgui_widgets.cpp SliderBehaviorT, whole numbers).
    const int place = (mouse >= 0.) ? static_cast<int>(mouse * (last + 1)) : move_to;
    if (place < 0 || place > last || place == *value) return false;
    *value = place;
    return true;
  };
  drawn.IsItemActive = [] { return mouse >= 0.; };
  imgui_function_table_instance() = &drawn;
  int failures = 0;
  std::array<bool, GATES.size()> healthy = {};
  for (size_t index = 0; index < GATES.size(); ++index) {
    const bool passed = GATES[index].passes();
    healthy[index] = passed;
    std::printf("%s: %s\n", passed ? "PASS" : "FAIL", GATES[index].name);
    failures += (passed ? 0 : 1);
  }
  struct Mutant {
    int number;
    size_t gate;
    const char* what;
  };
#define X(number, gate, what) {number, gate, what},
  constexpr std::array LEVEL_MUTANTS_LIST = std::to_array<Mutant>({LEVEL_MUTANTS(X)});
#undef X
  for (const Mutant& mutant : LEVEL_MUTANTS_LIST) {
    // 1: a key of the table misspelt.
    const auto shipped = page::LEVEL_TABLES;
    std::vector<page::LevelRow> rows(shipped.front().rows.begin(), shipped.front().rows.end());
    if (mutant.number == 1) {
      std::ranges::find(rows, std::string_view(BALANCED), &page::LevelRow::key)->key = "RayTracedReuseBalance";
      page::LEVEL_TABLES.front().rows = rows;
    }
    // 52, 54, 55, 57, 61: one number of Low's another one.
    for (const auto& [number, key, value] : {std::tuple{52, RR, 0.f}, std::tuple{54, RESOLUTION, 0.f}, std::tuple{55, BALANCED, 2.f},
                                             std::tuple{57, EFFECTS, 0.f}, std::tuple{61, TORCHES, 1.f}}) {
      if (mutant.number != number) continue;
      std::ranges::find(rows, std::string_view(key), &page::LevelRow::key)->values[LEVEL_LOW - 1] = value;
      page::LEVEL_TABLES.front().rows = rows;
    }
    // 64: Ultra's step from the time the row had three.
    if (mutant.number == 64) {
      std::ranges::find(rows, std::string_view(TORCHES), &page::LevelRow::key)->values[LEVEL_ULTRA - 1] = 2.f;
      page::LEVEL_TABLES.front().rows = rows;
    }
    // 26: the rows from before the levels forgotten.
    if (mutant.number == 26) page::LEVEL_TABLES.pop_back();
    tw_level_mutant = mutant.number;
    // A gate that is red without a fault catches nothing.
    const bool caught = healthy[mutant.gate] && !GATES[mutant.gate].passes();
    tw_level_mutant = 0;
    page::LEVEL_TABLES = shipped;
    std::printf("%s: %s in %s\n", caught ? "PASS caught" : (healthy[mutant.gate] ? "FAIL not caught" : "FAIL not judged (red without it)"),
                mutant.what, GATES[mutant.gate].name);
    failures += (caught ? 0 : 1);
  }
  std::printf(failures == 0 ? "QUALITY LEVELS: ALL PASSED\n" : "QUALITY LEVELS: %d FAILED\n", failures);
  return failures;
}
