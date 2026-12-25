/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// twattila/reshade_addons.hpp against ReShade's own config code (reshade_config.cpp): the file a player finds after a start,
// and which add-ons ReShade loads at the next one. Each case has its own folder and ReShade.ini. No device, no window.

#define ImTextureID ImU64  // as the add-ons, before ReShade's header: ImGui through its function table

#include <windows.h>
#include <deps/imgui/imgui.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include TW_RESHADE_ADDONS_HEADER

#include <source/ini_file.hpp>

namespace reshade {
ini_file& global_config();
}

extern std::vector<std::string> log_lines;

extern "C" __declspec(dllexport) const char* const NAME = "ReShade add-ons test";

namespace {

using Names = std::vector<std::string>;

const std::string DEPTH = "Generic Depth";
const std::string SYNC = "Effect Runtime Sync";
const std::string MARK = "TurnedOffOnce ";

int failures = 0;

void Check(bool passed, const std::string& what) {
  std::printf("%s %s\n", (passed ? "ok  " : "FAIL"), what.c_str());
  if (!passed) ++failures;
}

std::string ReadIni() {
  std::ifstream file(g_reshade_base_path / L"ReShade.ini", std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

bool HasLine(const std::string& line) {
  return ("\n" + ReadIni()).find("\n" + line + "\r\n") != std::string::npos;
}

// A game start: ReShade reads the list before any add-on is loaded (addon_manager.cpp, load_addons), RenoDX attaches, the player
// may click on the Add-ons page, ReShade saves. Returns the list this start went by.
Names Start(const std::function<void()>& attach, const std::function<void()>& play = nullptr) {
  reshade::ini_file::clear_cache();
  log_lines.clear();
  Names disabled;
  reshade::global_config().get("ADDON", "DisabledAddons", disabled);
  attach();
  if (play != nullptr) play();
  reshade::ini_file::flush_cache(g_reshade_base_path / L"ReShade.ini");
  return disabled;
}

void Attach() { twattila::reshade_addons::TurnOffOnce(); }

// The Add-ons page's checkbox (runtime_gui.cpp, draw_gui_addons).
void Click(const std::string& name) {
  Names disabled;
  reshade::global_config().get("ADDON", "DisabledAddons", disabled);
  if (const auto found = std::ranges::find(disabled, name); found != disabled.end()) {
    disabled.erase(found);
  } else {
    disabled.push_back(name);
  }
  reshade::global_config().set("ADDON", "DisabledAddons", disabled);
}

void Case(const std::wstring& name, const char* ini) {
  g_reshade_base_path = std::filesystem::current_path() / L"cases" / name;
  std::printf("-- %s\n", reinterpret_cast<const char*>(g_reshade_base_path.filename().u8string().c_str()));
  std::filesystem::create_directories(g_reshade_base_path);
  if (ini != nullptr) std::ofstream(g_reshade_base_path / L"ReShade.ini", std::ios::binary) << ini;
}

}  // namespace

int main() {
  std::filesystem::remove_all(std::filesystem::current_path() / L"cases");

  Case(L"no_key", "[GENERAL]\r\nPresetPath=.\\ReShadePreset.ini\r\n\r\n[renodx]\r\nfoo=2\r\n\r\n");
  Check(Start(Attach).empty(), "the first start itself is as before");
  Check(HasLine("DisabledAddons=Generic Depth,Effect Runtime Sync"), "both are listed, in the form ReShade writes");
  Check(HasLine("PresetPath=.\\ReShadePreset.ini") && HasLine("foo=2"), "the rest of the file stands");
  Check(HasLine(MARK + DEPTH + "=1") && HasLine(MARK + SYNC + "=1"), "both marks are set");
  Check(log_lines.size() == 1, "one log line");
  const std::string after_first = ReadIni();
  Check(Start(Attach) == Names{DEPTH, SYNC}, "the next start loads neither");
  Check(ReadIni() == after_first && log_lines.empty(), "the next start writes and says nothing");

  Case(L"no_file", nullptr);
  Start(Attach);
  Check(Start(Attach) == Names{DEPTH, SYNC}, "without a ReShade.ini: off from the second start");

  Case(L"empty_key", "[ADDON]\r\nDisabledAddons=\r\n\r\n");
  Start(Attach);
  Check(HasLine("DisabledAddons=Generic Depth,Effect Runtime Sync"), "an empty list is filled");

  Case(L"other_names", "[ADDON]\r\nDisabledAddons=RenoDX DevKit@renodx-devkit.addon64,One,, Two@a.addon64\r\nOverlayCollapsed=x\r\n\r\n");
  Start(Attach);
  Check(HasLine("DisabledAddons=RenoDX DevKit@renodx-devkit.addon64,One,, Two@a.addon64,Generic Depth,Effect Runtime Sync"), "other names stay in front, a comma in a name too");
  Check(HasLine("OverlayCollapsed=x"), "the section's other keys stay");

  for (const std::string& there : {DEPTH, SYNC}) {
    Case(there == DEPTH ? L"depth_there" : L"sync_there", ("[ADDON]\r\nDisabledAddons=" + there + ",Other@o.addon64\r\n\r\n").c_str());
    Start(Attach);
    Check(HasLine("DisabledAddons=" + there + ",Other@o.addon64," + (there == DEPTH ? SYNC : DEPTH)), there + " is there already: no name twice");
    Check(log_lines.size() == 1 && log_lines[0].find(there) == std::string::npos, "the log line names only the added one");
  }

  Case(L"both_there", "[ADDON]\r\nDisabledAddons=Effect Runtime Sync,Generic Depth\r\n\r\n");
  Start(Attach);
  Check(HasLine("DisabledAddons=Effect Runtime Sync,Generic Depth") && HasLine(MARK + DEPTH + "=1") && HasLine(MARK + SYNC + "=1") && log_lines.empty(),
        "both there: only the marks are written");

  Case(L"turned_on_again", nullptr);
  Start(Attach);
  Start(Attach, [] { Click(DEPTH); });
  Check(Start(Attach) == Names{SYNC}, "Generic Depth turned on again stays on");
  Start(Attach, [] { Click(SYNC); });
  const std::string both_on = ReadIni();
  Check(Start(Attach).empty() && Start(Attach).empty() && ReadIni() == both_on, "both turned on again stay on, the file is not touched");

  Case(L"click_at_first_start", nullptr);
  Start(Attach, [] { Click("Other@o.addon64"); });
  Check(HasLine("DisabledAddons=Generic Depth,Effect Runtime Sync,Other@o.addon64"), "the Add-ons page's own write in the same start keeps both");

  Case(L"read_only", "[GENERAL]\r\nPresetPath=x\r\n\r\n");
  const std::filesystem::path read_only = g_reshade_base_path / L"ReShade.ini";
  const std::string before = ReadIni();
  SetFileAttributesW(read_only.c_str(), FILE_ATTRIBUTE_READONLY);
  bool pending = true;
  Start(Attach, [&pending] { pending = reshade::global_config().has("ADDON", "DisabledAddons") || reshade::global_config().has("renodx", MARK + DEPTH); });
  Check(!pending && ReadIni() == before, "a read-only file: nothing is left for ReShade to save");
  Check(log_lines.size() == 1, "a read-only file: one log line");
  SetFileAttributesW(read_only.c_str(), FILE_ATTRIBUTE_NORMAL);
  Start(Attach);
  Check(Start(Attach) == Names{DEPTH, SYNC}, "writable again: done then");

  Case(L"only_sync", nullptr);
  Start([] { twattila::reshade_addons::TurnOffOnce({twattila::reshade_addons::EFFECT_RUNTIME_SYNC}); });
  Check(HasLine("DisabledAddons=Effect Runtime Sync"), "R.U.S.E.: Generic Depth stays on");
  Start(Attach);
  Check(HasLine("DisabledAddons=Effect Runtime Sync,Generic Depth"), "R.U.S.E.'s ReShade.ini copied to another game: Generic Depth too");

  Case(L"\u5168\u9762\u6226\u4e89 \u00e4", "[GENERAL]\r\nPresetPath=x\r\n\r\n");
  SetFileAttributesW((g_reshade_base_path / L"ReShade.ini").c_str(), FILE_ATTRIBUTE_READONLY);
  Start(Attach);
  Check(log_lines.size() == 1 && log_lines[0].find("can't be written") != std::string::npos, "a folder name outside the code page: the right file is looked at");
  SetFileAttributesW((g_reshade_base_path / L"ReShade.ini").c_str(), FILE_ATTRIBUTE_NORMAL);

  std::printf("%s, %d failed\n", (failures == 0 ? "PASS" : "FAIL"), failures);
  return failures == 0 ? 0 : 1;
}
