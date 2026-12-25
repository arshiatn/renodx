// twattila/old_addon_files.hpp Register and StandAside: whatever files of one add-on lie in the game folder, one "RenoDX" file runs,
// or none beside a former DLSS add-on. This program lays the files out next to each other (itself under the new files' names) and
// goes through the folder as ReShade does (addon_manager.cpp: the folder's order; one add-on for each exported NAME, a second file of
// a NAME already taken is refused): an old file that is not refused always runs, a new one is started and says what it did: runs,
// its page's one line, or the log's one line where it was refused. A ReShade without our ImGui version lists the file and then has no
// table for it: the new file must take itself off that list again.
// `old_addon_files.exe` runs the table; a copy started with "addon", "refused" or "old_reshade" is one add-on file. The exit code is the failures' count.
#define ImTextureID ImU64

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include "src/games/twattila/old_addon_files.hpp"

static std::string logged;
static int overlays = 0;
static bool refused = false;
static bool old_reshade = false;
static bool listed = false;  // in ReShade's list of add-ons
static const imgui_function_table NO_IMGUI = {};

extern "C" {
__declspec(dllexport) extern const char* const NAME = "Old add-on files test";
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return listed = !refused; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) { listed = false; }
__declspec(dllexport) const void* ReShadeGetImGuiFunctionTable(uint32_t) { return old_reshade ? nullptr : &NO_IMGUI; }
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { logged += message; }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterOverlay(const char*, void (*)(reshade::api::effect_runtime*)) { ++overlays; }
__declspec(dllexport) void ReShadeUnregisterOverlay(const char*, void (*)(reshade::api::effect_runtime*)) { --overlays; }
}

namespace settings = renodx::utils::settings;

struct File {
  std::wstring name;
  std::string exported_name;
  bool is_new = false;  // has Register and StandAside
  std::string wanted;   // "runs", "refused" (an old file), "ignored" (not an add-on file here), or what the player reads
  bool old_reshade = false;  // ReShade has no table for this file's ImGui version
};

#if defined(_WIN64)
#define OWN      L".addon64"
#define OWN_TEXT ".addon64"
#define OTHER    L".addon32"
#else
#define OWN      L".addon32"
#define OWN_TEXT ".addon32"
#define OTHER    L".addon64"
#endif

static std::string Off(const std::string& files) {
  return "This add-on is off: an older version of it is in the game folder too. Delete " + files + " and restart the game.";
}

static std::string Refused(const std::string& files) {
  return "This add-on was not started: ReShade starts only one RenoDX add-on, and the game folder also holds " + files
         + ". Delete the old file and restart the game.";
}

int wmain(int count, wchar_t** arguments) {
  std::wstring own_path(MAX_PATH, L'\0');
  own_path.resize(GetModuleFileNameW(nullptr, own_path.data(), MAX_PATH));
  if (count > 1) {
    refused = std::wstring(arguments[1]) == L"refused";
    old_reshade = std::wstring(arguments[1]) == L"old_reshade";
    settings::Setting row = {.key = "a_row", .label = "A row"};
    settings::Settings page = {&row};
    std::string said = "runs";
    if (!twattila::old_addon_files::Register(GetModuleHandleW(nullptr), L"renodx-game")) {
      constexpr std::string_view TAG = "[RenoDX] ";
      said = (logged.starts_with(TAG) && overlays == 0 ? logged.substr(TAG.size()) : "refused without a line in the log");
      if (listed) said = "refused, but still in ReShade's list";
    } else if (twattila::old_addon_files::StandAside(GetModuleHandleW(nullptr), L"renodx-game", &page)) {
      const bool one_page = page.size() == 1 && page[0]->is_visible() && overlays == 1 && logged.find(page[0]->label) != std::string::npos;
      said = (one_page ? page[0]->label : "no page or log line");
      settings::Use(DLL_PROCESS_DETACH, &page);
      if (overlays != 0) said = "the page stays after the unload";
    } else if (page.size() != 1 || page[0] != &row || overlays != 0 || !logged.empty()) {
      said = "runs, but its page or the log changed";
    }
    std::ofstream(own_path + L".said", std::ios::binary) << said;
    return 0;
  }

  const std::vector<std::pair<const char*, std::vector<File>>> cases = {
      {"alone", {{L"renodx-game" OWN, "RenoDX", true, "runs"}}},
      {"a new file with its version in the name, an old plain one",
       {{L"renodx-game-v2" OWN, "RenoDX", true, "runs"}, {L"renodx-game" OWN, "RenoDX", false, "refused"}}},
      {"a second download, an old plain one",
       {{L"renodx-game (1)" OWN, "RenoDX", true, "runs"}, {L"renodx-game" OWN, "RenoDX", false, "refused"}}},
      {"two new files, the newer first by name",
       {{L"renodx-game-a" OWN, "RenoDX", true, "runs"}, {L"renodx-game-b" OWN, "RenoDX", true, Refused("renodx-game-a" OWN_TEXT)}}},
      {"an old file with its version in the name, a new plain one",
       {{L"renodx-game-v1.04" OWN, "RenoDX", false, "runs"}, {L"renodx-game" OWN, "RenoDX", true, Refused("renodx-game-v1.04" OWN_TEXT)}}},
      {"the DLSS add-on alone",
       {{L"renodx-game_dlss" OWN, "RenoDX DLSS", false, "runs"}, {L"renodx-game" OWN, "RenoDX", true, Off("renodx-game_dlss" OWN_TEXT)}}},
      {"the DLSS add-on with its version in the name",
       {{L"renodx-game_dlss-v1.01" OWN, "RenoDX DLSS", false, "runs"},
        {L"renodx-game" OWN, "RenoDX", true, Off("renodx-game_dlss-v1.01" OWN_TEXT)}}},
      {"a new file, an old plain one and the DLSS add-on",
       {{L"renodx-game-v2" OWN, "RenoDX", true, Off("renodx-game_dlss" OWN_TEXT)},
        {L"renodx-game" OWN, "RenoDX", false, "refused"},
        {L"renodx-game_dlss" OWN, "RenoDX DLSS", false, "runs"}}},
      {"both old add-ons with their version in the name",
       {{L"renodx-game-v1.01" OWN, "RenoDX", false, "runs"},
        {L"renodx-game_dlss-v1.01" OWN, "RenoDX DLSS", false, "runs"},
        {L"renodx-game" OWN, "RenoDX", true, Refused("renodx-game-v1.01" OWN_TEXT ", renodx-game_dlss-v1.01" OWN_TEXT)}}},
      {"files that are not this add-on's",
       {{L"renodx-game2" OWN, "RenoDX", false, "refused"},
        {L"renodx-game2_dlss" OWN, "RenoDX 2 DLSS", false, "runs"},
        {L"renodx-other_dlss" OWN, "RenoDX Other DLSS", false, "runs"},
        {L"renodx-game_dlss" OTHER, "RenoDX DLSS", false, "ignored"},
        {L"renodx-game_dlss" OWN L".bak", "RenoDX DLSS", false, "ignored"},
        {L"renodx-game" OWN, "RenoDX", true, "runs"}}},
      {"refused, with files that are not this add-on's",
       {{L"renodx-game-v1.04" OWN, "RenoDX", false, "runs"},
        {L"renodx-game2" OWN, "RenoDX", false, "refused"},
        {L"renodx-game-v1.03" OTHER, "RenoDX", false, "ignored"},
        {L"renodx-game" OWN, "RenoDX", true, Refused("renodx-game-v1.04" OWN_TEXT)}}},
      {"an old file in capitals with the extension of both",
       {{L"RENODX-GAME-V1.addon", "RenoDX", false, "runs"}, {L"renodx-game" OWN, "RenoDX", true, Refused("RENODX-GAME-V1.addon")}}},
      {"a ReShade without our ImGui version",
       {{L"renodx-game" OWN, "RenoDX", true, "refused without a line in the log", true}}},
      {"the DLSS add-on in capitals with the extension of both",
       {{L"RENODX-GAME_DLSS.addon", "RenoDX DLSS", false, "runs"}, {L"renodx-game" OWN, "RenoDX", true, Off("RENODX-GAME_DLSS.addon")}}},
  };
  int failures = 0;
  const std::filesystem::path folder = std::filesystem::path(own_path).replace_filename(L"files");
  for (const auto& [what, files] : cases) {
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    for (const File& file : files) {
      if (file.is_new) {
        std::filesystem::copy_file(own_path, folder / file.name);
      } else {
        std::ofstream(folder / file.name) << "old";
      }
    }
    // The answers are written while the files are started: the folder is read once, before.
    std::vector<std::filesystem::path> in_folder_order;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
      in_folder_order.push_back(entry.path());
    }
    std::vector<std::string> taken_names;
    int running = 0;
    int dlss_running = 0;
    for (const std::filesystem::path& path : in_folder_order) {
      const File& file = *std::ranges::find(files, path.filename().wstring(), &File::name);
      std::string said = "ignored";
      if (path.extension() == L".addon" || path.extension() == OWN) {
        const bool name_taken = std::ranges::find(taken_names, file.exported_name) != taken_names.end();
        if (!name_taken) {
          taken_names.push_back(file.exported_name);
        }
        said = (name_taken ? "refused" : "runs");
        if (file.is_new) {
          std::wstring command = L"\"" + path.wstring() + (name_taken ? L"\" refused" : (file.old_reshade ? L"\" old_reshade" : L"\" addon"));
          STARTUPINFOW startup = {.cb = sizeof(startup)};
          PROCESS_INFORMATION process = {};
          if (CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE) {
            WaitForSingleObject(process.hProcess, 30000);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
          }
          std::ifstream answer(path.wstring() + L".said", std::ios::binary);
          said = (answer.is_open() ? std::string{std::istreambuf_iterator<char>(answer), {}} : "no answer");
        }
      }
      const bool good = said == file.wanted;
      std::printf("%s: %s: %ls: %s\n", (good ? "PASS" : "FAIL"), what, file.name.c_str(), said.c_str());
      failures += (good ? 0 : 1);
      running += (said == "runs" && file.exported_name == "RenoDX" ? 1 : 0);
      dlss_running += (said == "runs" && file.exported_name == "RenoDX DLSS" ? 1 : 0);
    }
    const bool one = running == 1 || (running == 0 && (dlss_running == 1 || std::ranges::any_of(files, &File::old_reshade)));
    std::printf("%s: %s: %d RenoDX file(s) and %d DLSS add-on(s) run\n", (one ? "PASS" : "FAIL"), what, running, dlss_running);
    failures += (one ? 0 : 1);
  }
  std::filesystem::remove_all(folder);
  std::printf(failures == 0 ? "OLD ADD-ON FILES: ALL PASSED\n" : "OLD ADD-ON FILES: %d FAILED\n", failures);
  return failures;
}
