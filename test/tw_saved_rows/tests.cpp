// settings_pages.hpp MoveSavedRayReconstruction (R-2360: the list lost D and E) over a fake ReShade.ini in this process: a
// value saved in the old order (Off, NVIDIA's, D, E, F) goes to its new place in all three presets, once. Bars set before
// the first run (12-19): 0 -> 0, 1 -> 1, 2 and 3 -> 1, 4 -> 2 (5, never in the list, -> 2); a preset without the row stays
// without; a second start, and a choice made after the move, change nothing; no other key is written but the revision.
// The exit code is the failures' count.
#include <windows.h>

#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "src/games/twattila/settings_pages.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Saved rows test";

static std::map<std::pair<std::string, std::string>, std::string> config;

extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char* section, const char* key, char* value, size_t* size) {
  const auto found = config.find({section, key});
  if (found == config.end() || found->second.size() >= *size) return false;
  *size = found->second.copy(value, found->second.size());
  value[*size] = '\0';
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

static constexpr const char* ROW = "AntiAliasingRayReconstruction";
static constexpr const char* REVISION = "RayReconstructionRevision";

int main() {
  int failures = 0;
  const auto check = [&failures](bool passed, const std::string& what) {
    std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
    failures += (passed ? 0 : 1);
  };
  const auto& global = renodx::utils::settings::global_name;
  const auto saved = [&global](const char* preset) -> std::optional<float> {
    const auto found = config.find({global + preset, ROW});
    return (found == config.end()) ? std::nullopt : std::optional(std::stof(found->second));
  };
  for (const auto& [before, after] : {std::pair{0.f, 0.f}, std::pair{1.f, 1.f}, std::pair{2.f, 1.f}, std::pair{3.f, 1.f}, std::pair{4.f, 2.f}, std::pair{5.f, 2.f}}) {
    config.clear();
    for (const char* preset : {"-preset1", "-preset2", "-preset3"}) {
      reshade::set_config_value(nullptr, (global + preset).c_str(), ROW, before);
    }
    twattila::graphics_page::MoveSavedRayReconstruction();
    const bool moved = saved("-preset1") == after && saved("-preset2") == after && saved("-preset3") == after;
    check(moved && config.size() == 4 && config[{global, REVISION}] == "1", "saved " + std::to_string(int(before)) + " -> " + std::to_string(int(after)));
    const auto once = config;
    twattila::graphics_page::MoveSavedRayReconstruction();
    check(config == once, "a second start changes nothing");
  }
  // F chosen after the move (2, D's old place), and a preset that never had the row.
  config.clear();
  twattila::graphics_page::MoveSavedRayReconstruction();
  check(config.size() == 1, "no row saved: none made");
  reshade::set_config_value(nullptr, (global + "-preset2").c_str(), ROW, 2.f);
  twattila::graphics_page::MoveSavedRayReconstruction();
  check(saved("-preset2") == 2.f && !saved("-preset1") && !saved("-preset3"), "a choice made after the move stays");
  std::printf(failures == 0 ? "SAVED ROWS: ALL PASSED\n" : "SAVED ROWS: %d FAILED\n", failures);
  return failures;
}
