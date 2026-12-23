/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// R.U.S.E.'s Option.ini ([advanced_video]) set by the add-on's rows: values its menu doesn't offer, its anti-aliasing and
// its Render size reduction. The game reads the file before its device and writes it only when its options menu applies.
#pragma once

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <include/reshade.hpp>

#include "../twattila/frame_history.hpp"

namespace ruse::option_ini {

constexpr char CONFIG[] = "RUSE Option.ini";  // ReShade.ini's section: the game's own value and the one written over it

struct GameOption {
  std::vector<std::string> option_keys;  // [advanced_video]
  std::vector<float> values;             // one per label after Game's
  bool factors = false;                  // the values scale the game's own
  bool scales = false;                   // the values are parts of the display's size: the game's divider for them
  bool needs_helper = false;             // the game's own value while the helper isn't beside the add-on
};

// MainRTDivider for `scale` of a display's size: whole pixels in the display's shape [NV: DLSS Programming Guide 310.9.16
// 3.2.2.1]. The game divides the display's size by the file's six digits; a quarter pixel more than wanted keeps the wanted
// size whether it rounds or cuts off.
inline float RenderDivider(uint32_t display_width, uint32_t display_height, float scale) {
  const float exact = twattila::frame_history::AspectScale(display_width, display_height, scale);
  if (exact >= 1.f) return 1.f;
  const auto width = static_cast<float>(display_width);
  return width / ((width * exact) + 0.25f);
}

// `choice` 0: the game's own value back. The game's own is kept in ReShade.ini; a value the menu set over ours becomes it.
inline void Apply(const std::filesystem::path& path, const GameOption& option, int choice, uint32_t display_width, uint32_t display_height) {
  std::string text;
  {
    std::ifstream file(path, std::ios::binary);
    text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
  }
  const size_t section = text.find("[advanced_video]");
  if (section == std::string::npos) {
    reshade::log::message(reshade::log::level::warning, "[R.U.S.E.] Option.ini has no [advanced_video] section: the game's settings weren't changed");
    return;
  }
  const size_t section_end = std::min(text.find("\n[", section), text.size());
  std::string changes;
  for (const std::string& name : option.option_keys) {
    const std::string needle = "\t" + name + " = ";
    const size_t at = text.find(needle, section);
    if (at == std::string::npos || at > section_end) continue;  // only values the game wrote
    const size_t value_at = at + needle.size();
    const size_t value_end = std::min(text.find_first_of("\r\n", value_at), text.size());
    const std::string current_text = text.substr(value_at, value_end - value_at);
    float game = 0.f;
    std::from_chars(current_text.data(), current_text.data() + current_text.size(), game);
    const std::string game_key = name + ".Game";
    const std::string written_key = name + ".Written";
    // Still the value this add-on wrote: the game's own is the one kept; else the menu's new value is the game's.
    char written_text[32] = "";
    size_t written_size = sizeof(written_text) - 1;
    if (reshade::get_config_value(nullptr, CONFIG, written_key.c_str(), written_text, &written_size)
        && current_text == written_text) {
      reshade::get_config_value(nullptr, CONFIG, game_key.c_str(), game);
    }
    float wanted = game;
    if (choice > 0 && choice <= static_cast<int>(option.values.size())) {
      wanted = option.values[choice - 1];
      if (option.factors) {
        wanted *= game;
      } else if (option.scales) {
        wanted = RenderDivider(display_width, display_height, wanted);
      }
    }
    const std::string wanted_text = std::format("{:g}", wanted);
    if (wanted == game) {
      reshade::set_config_value(nullptr, CONFIG, game_key.c_str(), static_cast<const char*>(nullptr));
      reshade::set_config_value(nullptr, CONFIG, written_key.c_str(), static_cast<const char*>(nullptr));
    } else {
      reshade::set_config_value(nullptr, CONFIG, game_key.c_str(), game);
      reshade::set_config_value(nullptr, CONFIG, written_key.c_str(), wanted_text.c_str());
    }
    if (wanted_text == current_text) continue;
    text.replace(value_at, value_end - value_at, wanted_text);
    changes += std::format("{}{} {} -> {}", (changes.empty() ? "" : ", "), name, current_text, wanted_text);
  }
  if (changes.empty()) return;
  auto temporary = path;
  temporary += L".renodx";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    if (!file) {
      reshade::log::message(reshade::log::level::error, std::format("[R.U.S.E.] Option.ini not changed ({}): its copy couldn't be written", changes).c_str());
      DeleteFileW(temporary.c_str());
      return;
    }
  }
  if (MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) == FALSE) {
    reshade::log::message(reshade::log::level::error,
                          std::format("[R.U.S.E.] Option.ini not changed ({}): the file couldn't be replaced (error {})", changes, GetLastError()).c_str());
    DeleteFileW(temporary.c_str());
    return;
  }
  reshade::log::message(reshade::log::level::info,
                        std::format("[R.U.S.E.] Option.ini {} (the game reads it at its next start)", changes).c_str());
}

}  // namespace ruse::option_ini
