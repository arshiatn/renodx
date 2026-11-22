/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>

#include "../../utils/log.hpp"
#include "../talesofarise_dlss/code_patch.hpp"

// Shadow Map Size: the sun's shadow atlas holds 2 x 2 cascade tiles of the cascade size (EoCApp.exe's shadow render
// stage). The stage takes the size from a table by min(Shadow Quality, 2) ({2048, 1024, 1024}: the highest quality's
// 2048 cascades, a 4096 atlas) when it is made and when Shadow Quality changes; CascadedShaderSet::SwitchTo then picks
// the 1024 or the 2048 shader set by it, and any other size is the game's assert (a crash). 4096: SwitchTo's second
// compare (cmp 0x800; je) becomes "not 1024" (cmp 0x400; jne), so 2048 and 4096 both take the 2048 sets, whose filters
// (shaders/pcf*2048, pcss*2048) take the texel from the atlas's width; then the table's 2048 becomes 4096, read the
// next time the game makes its shadows (a restart). The compare stays patched once written: it is right at either size,
// and the stage may still hold 4096 cascades after the row is turned off.
namespace divinity2::shadow_map {

namespace internal {

// movsxd rax, ecx; mov [rsi + 0x2f0], ecx; movzx eax, word ptr [rdx + rax * 2 + table]; mov [rsi + 0x340], ax
// (rdx: the image base, so the displacement is the table's RVA).
constexpr std::string_view TABLE_READ = "48 63 C1 89 8E F0 02 00 00 0F B7 84 42 ?? ?? ?? ?? 66 89 86 40 03 00 00";
constexpr size_t TABLE_DISPLACEMENT = 13;
// cmp r8d, 0x400; je 1024; cmp r8d, 0x800; je 2048; call [assert]: SwitchTo's 2- and 4-cascade cases.
constexpr std::string_view SIZE_SWITCH = "41 81 F8 00 04 00 00 74 ?? 41 81 F8 00 08 00 00 74 07 FF 15";
constexpr size_t SIZE_SWITCH_PATCH = 13;  // from 0x800's second byte to the je
constexpr std::array<uint16_t, 3> GAME_SIZES = {2048, 1024, 1024};
constexpr uint16_t LARGER_SIZE = 4096;

static uint16_t* table = nullptr;  // null: not found (another game version), the row does nothing
static std::array<talesofarise::code_patch::CodePatch, 2> size_switches;

}  // namespace internal

// The highest Shadow Quality's cascade size from the next time the game makes its shadows: 4096 (`larger`) or 2048.
inline void Set(bool larger) {
  if (internal::table == nullptr) return;
  if (larger) {
    for (auto& patch : internal::size_switches) {
      if (!talesofarise::code_patch::ApplyCodePatch(&patch, true)) {
        renodx::utils::log::e("[Divinity 2] Shadow Map Size: the shader set choice not patched (", patch.details, "), 2048 kept");
        return;
      }
    }
  }
  const uint16_t size = (larger ? internal::LARGER_SIZE : internal::GAME_SIZES[0]);
  if (*internal::table == size) return;
  DWORD protection = 0;
  if (VirtualProtect(internal::table, sizeof(size), PAGE_READWRITE, &protection) == FALSE) {
    renodx::utils::log::e("[Divinity 2] Shadow Map Size: the size table not writable (", GetLastError(), ")");
    return;
  }
  *internal::table = size;
  VirtualProtect(internal::table, sizeof(size), protection, &protection);
}

// At attach, before the game makes its shadows: finds the table and SwitchTo's compares, then Set.
inline void Install(bool larger) {
  if (internal::table == nullptr) {
    std::string details;
    uint8_t* read = talesofarise::code_patch::FindPattern(internal::TABLE_READ, &details);
    const auto switches = talesofarise::code_patch::FindPatterns(internal::SIZE_SWITCH);
    if (read == nullptr || switches.size() != internal::size_switches.size()) {
      renodx::utils::log::i("[Divinity 2] Shadow Map Size: not found (size table ", details, ", ", switches.size(), " size switches)");
      return;
    }
    int32_t table_rva = 0;
    std::memcpy(&table_rva, read + internal::TABLE_DISPLACEMENT, sizeof(table_rva));
    auto* table = reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr)) + table_rva);
    if (std::memcmp(table, internal::GAME_SIZES.data(), sizeof(internal::GAME_SIZES)) != 0) {
      renodx::utils::log::i("[Divinity 2] Shadow Map Size: the size table is not the game's {2048, 1024, 1024}, left alone");
      return;
    }
    for (size_t index = 0; index < switches.size(); ++index) {
      internal::size_switches[index] = {
          .address = switches[index] + internal::SIZE_SWITCH_PATCH,
          .original = {0x08, 0x00, 0x00, 0x74},
          .replacement = {0x04, 0x00, 0x00, 0x75},
          .details = std::format("SwitchTo at exe+0x{:X}", switches[index] - reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr))),
      };
    }
    internal::table = table;
    renodx::utils::log::i("[Divinity 2] Shadow Map Size: found (", details, ")");
  }
  Set(larger);
}

// Detach: the game's size back in the table (SwitchTo's compares stay, see above).
inline void Uninstall() {
  Set(false);
}

}  // namespace divinity2::shadow_map
