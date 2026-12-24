// twattila/old_addon_files.hpp StandAside: of any number of files of one add-on in the game folder exactly one works. This program
// lays the files out next to each other (itself under the new files' names, a file with a version alone for an old add-on, which
// always works), starts every new file as ReShade would, and reads what each says: off or not, its page's one line, the log's.
// `old_addon_files.exe` runs the table; a copy started with "addon" is one add-on file. The exit code is the failures' count.
#define ImTextureID ImU64

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include "src/games/twattila/old_addon_files.hpp"

static std::string logged;
static int overlays = 0;

extern "C" {
__declspec(dllexport) extern const char* const NAME = "Old add-on files test";
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { logged += message; }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterOverlay(const char*, void (*)(reshade::api::effect_runtime*)) { ++overlays; }
__declspec(dllexport) void ReShadeUnregisterOverlay(const char*, void (*)(reshade::api::effect_runtime*)) { --overlays; }
}

namespace settings = renodx::utils::settings;

struct File {
  std::wstring name;
  uint16_t version;    // 0: no version resource
  bool is_new;         // has StandAside
  std::string deletes;  // what its page names ("": it works)
};

#if defined(_WIN64)
#define OWN L".addon64"
#define OWN_TEXT ".addon64"
#define OTHER L".addon32"
#else
#define OWN L".addon32"
#define OWN_TEXT ".addon32"
#define OTHER L".addon64"
#endif

int wmain(int count, wchar_t** arguments) {
  std::wstring own_path(MAX_PATH, L'\0');
  own_path.resize(GetModuleFileNameW(nullptr, own_path.data(), MAX_PATH));
  if (count > 1) {
    settings::Setting row = {.key = "a_row", .label = "A row"};
    settings::Settings page = {&row};
    std::string said;
    if (twattila::old_addon_files::StandAside(GetModuleHandleW(nullptr), L"renodx-game", &page)) {
      const bool one_page = page.size() == 1 && page[0]->is_visible() && overlays == 1 && logged.find(page[0]->label) != std::string::npos;
      said = (one_page ? page[0]->label : "no page or log line");
      settings::Use(DLL_PROCESS_DETACH, &page);
      if (overlays != 0) said = "the page stays after the unload";
    } else if (page.size() != 1 || page[0] != &row || overlays != 0 || !logged.empty()) {
      said = "works, but its page or the log changed";
    }
    std::ofstream(own_path + L".said", std::ios::binary) << said;
    return 0;
  }

  const std::vector<std::pair<const char*, std::vector<File>>> cases = {
      {"alone", {{L"renodx-game" OWN, 3, true, ""}}},
      {"a release with its version in the name", {{L"renodx-game-v1.04" OWN, 1, false, ""}, {L"renodx-game" OWN, 3, true, "renodx-game-v1.04" OWN_TEXT}}},
      {"the DLSS add-on alone", {{L"renodx-game_dlss" OWN, 1, false, ""}, {L"renodx-game" OWN, 3, true, "renodx-game_dlss" OWN_TEXT}}},
      {"two old add-ons",
       {{L"renodx-game-v1.01" OWN, 1, false, ""},
        {L"renodx-game_dlss-v1.01" OWN, 1, false, ""},
        {L"renodx-game" OWN, 3, true, "renodx-game-v1.01" OWN_TEXT ", renodx-game_dlss-v1.01" OWN_TEXT}}},
      {"files that are not this add-on's",
       {{L"renodx-game2" OWN, 1, false, ""},
        {L"renodx-game2-v1.01" OWN, 1, false, ""},
        {L"renodx-devkit" OWN, 1, false, ""},
        {L"renodx-game-v1.04" OTHER, 1, false, ""},
        {L"renodx-game" OWN L".bak", 1, false, ""},
        {L"renodx-game" OWN, 3, true, ""}}},
      {"two new files", {{L"renodx-game-v2" OWN, 2, true, ""}, {L"renodx-game-v3" OWN, 3, true, "renodx-game-v2" OWN_TEXT}}},
      {"two new files, the newer first by name", {{L"renodx-game-a" OWN, 3, true, "renodx-game-b" OWN_TEXT}, {L"renodx-game-b" OWN, 2, true, ""}}},
      {"one new file twice", {{L"renodx-game (1)" OWN, 3, true, ""}, {L"renodx-game" OWN, 3, true, "renodx-game (1)" OWN_TEXT}}},
      {"an old file without a version, in capitals", {{L"RENODX-GAME-V1.addon", 0, false, ""}, {L"renodx-game" OWN, 3, true, "RENODX-GAME-V1.addon"}}},
      {"an old one and two new ones",
       {{L"renodx-game-v1" OWN, 1, false, ""},
        {L"renodx-game-v2" OWN, 2, true, "renodx-game-v1" OWN_TEXT},
        {L"renodx-game-v3" OWN, 3, true, "renodx-game-v1" OWN_TEXT ", renodx-game-v2" OWN_TEXT}}},
  };
  int failures = 0;
  const std::filesystem::path folder = std::filesystem::path(own_path).replace_filename(L"files");
  for (const auto& [what, files] : cases) {
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    for (const File& file : files) {
      std::filesystem::copy_file(own_path, folder / file.name);
      if (file.version == 0) continue;
      // VS_VERSIONINFO: length, value length, type 0, its name, then the fixed part.
      struct {
        uint16_t length = sizeof(*this);
        uint16_t value_length = sizeof(VS_FIXEDFILEINFO);
        uint16_t type = 0;
        wchar_t name[17] = L"VS_VERSION_INFO";
        VS_FIXEDFILEINFO info = {.dwSignature = VS_FFI_SIGNATURE, .dwStrucVersion = VS_FFI_STRUCVERSION};
      } version;
      version.info.dwFileVersionMS = MAKELONG(2026, 0);
      version.info.dwFileVersionLS = MAKELONG(0, file.version);
      const HANDLE update = BeginUpdateResourceW((folder / file.name).c_str(), FALSE);
      if (UpdateResourceW(update, MAKEINTRESOURCEW(16), MAKEINTRESOURCEW(VS_VERSION_INFO), 1033, &version, sizeof(version)) == FALSE
          || EndUpdateResourceW(update, FALSE) == FALSE) {
        std::printf("FAIL: %s: no version written (%lu)\n", what, GetLastError());
        ++failures;
      }
    }
    int working = 0;
    bool other_add_ons = false;
    for (const File& file : files) {
      const std::filesystem::path path = folder / file.name;
      if (!file.is_new) {
        // Every old file of the case works, except the case of other add-ons' files.
        other_add_ons = other_add_ons || files.back().deletes.empty();
        continue;
      }
      std::wstring command = L"\"" + path.wstring() + L"\" addon";
      STARTUPINFOW startup = {.cb = sizeof(startup)};
      PROCESS_INFORMATION process = {};
      if (CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE) {
        WaitForSingleObject(process.hProcess, 30000);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
      }
      std::ifstream answer(path.wstring() + L".said", std::ios::binary);
      const bool answered = answer.is_open();
      const std::string said{std::istreambuf_iterator<char>(answer), {}};
      const std::string wanted =
          (file.deletes.empty() ? ""
                                : "This add-on is off: an older version of it is in the game folder too. Delete " + file.deletes + " and restart the game.");
      const bool good = answered && said == wanted;
      std::printf("%s: %s: %ls: %s\n", (good ? "PASS" : "FAIL"), what, file.name.c_str(), (!answered ? "no answer" : (said.empty() ? "works" : said.c_str())));
      failures += (good ? 0 : 1);
      working += (answered && said.empty() ? 1 : 0);
    }
    const bool has_old = !other_add_ons && std::ranges::any_of(files, [](const File& file) { return !file.is_new; });
    const bool one = working == (has_old ? 0 : 1);
    std::printf("%s: %s: %d new file(s) work%s\n", (one ? "PASS" : "FAIL"), what, working, (has_old ? " beside the old" : ""));
    failures += (one ? 0 : 1);
  }
  std::filesystem::remove_all(folder);
  std::printf(failures == 0 ? "OLD ADD-ON FILES: ALL PASSED\n" : "OLD ADD-ON FILES: %d FAILED\n", failures);
  return failures;
}
