/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Graphics 1 of 2's three preset buttons over the add-on's own page (dlss_graphics.hpp AppendPage): each puts this game's own
 * rows back to their defaults (Path Tracing Samples 4 -> 1, ...), as the page's shared rows, and leaves Ray Tracing in the
 * Helper (it needs a restart). Nothing is drawn, no add-on is registered.
 * The control (N, not here): AppendPage without the loop over the buttons must fail.
 * Built and run by test/tw_tales_unit; -Tests page_presets.
 */

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>

#include "../addon.cpp"

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}

int main() {
  namespace page_settings = renodx::utils::settings;
  int failures = 0;
  const auto check = [&failures](bool passed, const std::string& what) {
    std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
    failures += (passed ? 0 : 1);
  };
  std::vector<page_settings::Setting*> page;
  talesofarise::dlss_graphics::AppendPage(&page);
  page_settings::settings = &page;

  struct OwnRow {
    const char* key;
    float changed;
    float wanted;
  };
  constexpr std::array<OwnRow, 6> OWN_ROWS = {{
      {.key = "PathTracingSamples", .changed = 4.f, .wanted = 1.f},
      {.key = "PathTracingReorder", .changed = 1.f, .wanted = 0.f},
      {.key = "RayTracedCharacterShadows", .changed = 0.f, .wanted = 1.f},
      {.key = "AmbientOcclusionHalo", .changed = 2.f, .wanted = 1.f},
      {.key = "GlobalIlluminationGameOpenSky", .changed = 0.f, .wanted = 1.f},
      {.key = "RayTracingInHelper", .changed = 1.f, .wanted = 1.f},
  }};
  uint32_t buttons = 0;
  for (auto* const button : page) {
    if (button->group != "page-presets") continue;
    ++buttons;
    for (const OwnRow& own : OWN_ROWS) {
      check(page_settings::UpdateSetting(own.key, own.changed), std::string(own.key) + " is on the page");
    }
    button->on_change();
    for (const OwnRow& own : OWN_ROWS) {
      const float value = page_settings::FindSetting(own.key)->GetValue();
      check(value == own.wanted, button->label + ": " + own.key + " " + std::to_string(own.changed) + " -> " + std::to_string(value));
    }
  }
  check(buttons == 3, "three preset buttons");
  std::printf(failures == 0 ? "PASS page_presets\n" : "FAIL page_presets: %d\n", failures);
  return failures == 0 ? 0 : 1;
}
