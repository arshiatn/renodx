/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReShade's config functions as ReShade ships them, exported by the test program in ReShade's place: its own ini_file.cpp, and
// the bodies run.ps1 cuts out of its addon.cpp (GetBasePath to SetConfigArray). The log goes to the test.

#define RESHADE_API_LIBRARY_EXPORT

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include <include/reshade.hpp>
#include <source/ini_file.hpp>

std::filesystem::path g_reshade_dll_path;
std::filesystem::path g_reshade_base_path;
std::filesystem::path g_target_executable_path;
std::vector<std::string> log_lines;

namespace reshade {

ini_file& global_config();

struct runtime : api::effect_runtime {
  std::filesystem::path get_config_path() const { return g_reshade_base_path / L"ReShade2.ini"; }
};

}  // namespace reshade

void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }
bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
void ReShadeUnregisterAddon(void*) {}

#include "reshade_addon_config.h"
