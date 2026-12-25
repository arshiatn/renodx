// The render scale's region rows behind another patch (view_share.hpp OnCreatePipeline): every pixel shader of a game's dump
// created as the game would, through the create callbacks its add-on registers, in the add-on's own order and with its own
// tables (run.ps1 cuts both out of the add-on's addon.cpp: games.h). In six games the screen-space shadows' patch comes first, in
// Thrones of Britannia the water's too; Attila's render scale comes before both. No card: shader bytes alone.
// 1. A shader with a region row that the shadows patch gets its region reads: as many as the render scale finds in the game's
//    own bytes, one or more, under the game's hash in the add-on's log, and its draw asks for the row's slots. The counts of those
//    shaders and reads per game are the bars (the listings' count, written before the first run).
// 2. Every patched shader's last code still stands for the game's hash (OriginalHash). Water Caustics, behind both patches in
//    Rome II and Warhammer, takes each of its waters.
// Must fail in the six games: the render scale's row looked up by the patched bytes' hash (run.ps1 builds that form as `old`).
// The last bytes of every shader go to a file: run.ps1 compares the two builds' (Attila: none differs; the other games:
// those rows and those waters alone).
// tests.exe <game's folder name> <file for the bytes' hashes> <folder of .cso files>...
#include <windows.h>
#include <d3d11.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "src/games/twattila/forward_shadows.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/screen_space_shadows.hpp"
#include "src/games/twattila/view_share.hpp"
#include "src/games/twattila/water_effects.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

#include "games.h"

namespace shadows = twattila::screen_space_shadows;
namespace view_share = twattila::view_share;
namespace water_effects = twattila::water_effects;

// The region reads the add-on's log names per shader.
static std::map<uint32_t, uint32_t> logged_reads;

extern "C" __declspec(dllexport) const char* const NAME = "Patch order test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::string_view text = message;
  constexpr std::string_view SHADER = "Render scale: pixel shader 0x";
  constexpr std::string_view READS = " region reads";
  const size_t shader = text.find(SHADER);
  const size_t reads = text.find(READS);
  if (shader == std::string_view::npos || reads == std::string_view::npos) return;
  const size_t count = text.rfind(' ', reads - 1) + 1;
  logged_reads[std::stoul(std::string(text.substr(shader + SHADER.size(), 8)), nullptr, 16)] = std::stoul(std::string(text.substr(count, reads - count)));
}
// ReShade's module is the one with these (reshade.hpp get_reshade_module_handle): the add-on's log goes to the one above.
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

// The shaders with a region row that the shadows' patch changes, and their region reads (2 in the battle's seas of Rome II and
// Thrones, whose slots hold two overlays); the waters Water Caustics has to take. LISTED: no bar.
constexpr uint32_t LISTED = UINT32_MAX;
struct Bar {
  std::string_view game;
  uint32_t rows = LISTED;
  uint32_t reads = LISTED;
  uint32_t waters = LISTED;
};
constexpr std::array<Bar, 7> BARS = {{
    {.game = "twattila"},
    {.game = "twrome2", .rows = 32, .reads = 36, .waters = 17},
    {.game = "twthronesofbritannia", .rows = 26, .reads = 27},
    {.game = "twwarhammer", .rows = 19, .reads = 19, .waters = 1},
    {.game = "twwarhammer2", .rows = 31, .reads = 31},
    {.game = "twtroy", .rows = 12, .reads = 12},
    {.game = "twpharaohdynasties", .rows = 12, .reads = 12},
}};

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  const std::string_view name = argv[1];
  const auto game = std::ranges::find(GAMES, name, &Game::name);
  const auto bar = std::ranges::find(BARS, name, &Bar::game);
  if (game == GAMES.end() || bar == BARS.end()) {
    std::printf("NOTHING RAN: no game %s\n", argv[1]);
    return 2;
  }
  game->install();
  auto& scale = view_share::internal::runtime;
  const std::unordered_map<uint32_t, view_share::internal::Reads> rows = scale.region_reads;
  for (const auto callback : renodx::utils::pipeline::internal::shared.data->on_create_callbacks) {
    std::printf("%s ", callback == shadows::internal::OnCreatePipeline      ? "shadows"
                       : callback == view_share::internal::OnCreatePipeline ? "render-scale"
                       : callback == water_effects::OnCreateWater           ? "water"
                                                                            : "other");
  }
  std::printf("(%s's order)\n", argv[1]);

  std::map<uint32_t, std::filesystem::path> files;
  for (int index = 3; index < argc; ++index) {
    for (const auto& entry : std::filesystem::directory_iterator(argv[index])) {
      const std::string file = entry.path().filename().string();
      if (file.starts_with("0x") && file.ends_with(".cso") && file.find(".ps_") != std::string::npos) {
        files.try_emplace(std::stoul(file.substr(2, 8), nullptr, 16), entry.path());
      }
    }
  }
  int failures = 0;
  const auto fail = [&failures](uint32_t hash, const std::string& what) {
    if (++failures <= 40) std::printf("FAIL: %08X %s\n", hash, what.c_str());
  };
  mock::Device device;
  std::ofstream bytes(argv[2]);
  uint32_t patched_rows = 0, region_reads = 0, patched = 0;
  for (const auto& [hash, path] : files) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> code{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (renodx::utils::hash::ComputeCRC32(code.data(), code.size()) != hash) {
      fail(hash, "is not its file's hash");
      continue;
    }
    reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
    const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = &desc};
    const bool modified = renodx::utils::pipeline::OnCreatePipeline(&device, {}, 1, &subobject);
    bytes << std::format("{:08X} {:08X}\n", hash, renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(desc.code), desc.code_size));
    if (modified) {
      ++patched;
      // 2.
      if (view_share::OriginalHash(desc.code) != hash) fail(hash, "is no longer known by the game's hash");
    }
    // 1.
    const auto row = rows.find(hash);
    if (row == rows.end()) continue;
    const auto shadow = shadows::internal::runtime.patched.find(hash);
    const bool shadowed = shadow != shadows::internal::runtime.patched.end() && !shadow->second.empty();
    const auto reflection = view_share::internal::Reflect(code, twattila::dxbc::Read(code), scale.whole_textures, scale.target_sizes);
    const uint32_t wanted = view_share::internal::Patch(code, reflection, row->second.region_slots, scale.viewport_chains).region;
    patched_rows += shadowed ? 1 : 0;
    region_reads += shadowed ? wanted : 0;
    if (wanted == 0) {
      if (shadowed) fail(hash, "has a region row and no region read in the game's own bytes");
      continue;
    }
    const auto found = logged_reads.find(hash);
    const uint32_t reads = (found != logged_reads.end() ? found->second : 0);
    if (reads != wanted) fail(hash, std::format("{} of {} region reads{}", reads, wanted, shadowed ? " behind the shadows' patch" : ""));
    const auto draw = scale.wanted_code.find(desc.code);
    if (draw == scale.wanted_code.end() || draw->second.region_slots != row->second.region_slots) {
      fail(hash, "is drawn without its row's slots");
    }
  }
  uint32_t waters = 0;
  for (const auto& water : game->waters) {
    if (!game->caustics_at_creation || water.material_water || !water.caustics) continue;
    const auto taken = water_effects::water_patched.find(water.hash);
    if (taken != water_effects::water_patched.end() && !taken->second.empty()) {
      ++waters;
    } else if (bar->waters != LISTED) {
      fail(water.hash, "is not taken by Water Caustics");
    } else {
      std::printf("listed: water %08X is not taken by Water Caustics\n", water.hash);
    }
  }
  const auto count = [&failures](const char* what, uint32_t value, uint32_t wanted) {
    std::printf("%s: %u", what, value);
    if (wanted == LISTED) {
      std::printf(" (listed)");
    } else if (value != wanted) {
      ++failures;
      std::printf(", FAIL: the bar is %u", wanted);
    }
    std::printf("\n");
  };
  std::printf("%zu pixel shaders, %u patched\n", files.size(), patched);
  count("shaders with a region row that the shadows patch", patched_rows, bar->rows);
  count("their region reads", region_reads, bar->reads);
  count("waters taken by Water Caustics", waters, bar->waters);
  std::printf("%s: %s (%d)\n", argv[1], failures == 0 ? "PASSED" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
