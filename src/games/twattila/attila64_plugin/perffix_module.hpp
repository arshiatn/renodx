/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <cstdint>
#include <cstring>

#include "cpu_isa.hpp"
#include "sites.h"

// Which PerfFix the process holds, for the plugin's PerfFix blocks step and the add-on's two CPU-page rows that need
// it: the step's forms are written over the blocks one known version placed (sites.h PFX_BLOCKS), and its safety rests
// on that version's own watcher thread, so any other version counts as not there. Only his module's code section is
// read, to tell the version; none of his code or data is used.
namespace twattila::attila64_plugin::perffix_module {

enum ModuleState : uint8_t { PERFFIX_NOT_LOADED, PERFFIX_OTHER_VERSION, PERFFIX_771 };

// The state of the module loaded as perffix64.dll (a copy under another name is not looked for): 7.7.1 when the
// FNV-1a 64 of its loaded .text section is sites.h's PERFFIX_771_TEXT_HASH (that section holds no relocation, so the
// value is the same at every load address). text_hash, when given, gets the value read: 0 without the module or its
// section. The loop is battle_step.hpp's Fnv1a, written out: the add-on includes this header without the plugin's
// battle step.
[[nodiscard]] inline ModuleState PerfFixModuleState(uint64_t* text_hash = nullptr) {
  uint64_t hash = 0;
  if (const auto* image = reinterpret_cast<const uint8_t*>(GetModuleHandleW(L"perffix64.dll")); image != nullptr) {
    const auto* headers =
        reinterpret_cast<const IMAGE_NT_HEADERS*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(headers);
    for (WORD index = 0; index < headers->FileHeader.NumberOfSections; ++index, ++section) {
      if (std::memcmp(section->Name, ".text\0\0", sizeof(section->Name)) != 0) continue;
      hash = 0xcbf29ce484222325;
      for (DWORD offset = 0; offset < section->Misc.VirtualSize; ++offset) {
        hash = (hash ^ image[section->VirtualAddress + offset]) * 0x100000001b3;
      }
      break;
    }
    if (text_hash != nullptr) {
      *text_hash = hash;
    }
    return ((hash == PERFFIX_771_TEXT_HASH) ? PERFFIX_771 : PERFFIX_OTHER_VERSION);
  }
  if (text_hash != nullptr) {
    *text_hash = 0;
  }
  return PERFFIX_NOT_LOADED;
}

// How a CPU-page row that needs PerfFix 7.7.1 shows: the instruction-set row's own rule first (cpu_isa.hpp IsaRowFor:
// hidden where the CPU lacks the set, greyed with Windows' text where Windows keeps it off), then greyed with this
// text without PerfFix 7.7.1. A row without an instruction set passes IsaRowFor(ISA_USABLE). Its callers: the add-on's
// AVX-512 Game Code and Faster Engine Fix Conversions rows, both with the AVX-512F row.
[[nodiscard]] constexpr cpu_isa::IsaRow PerfFixRowFor(cpu_isa::IsaRow isa_row, ModuleState state) {
  if (!isa_row.shown || !isa_row.enabled || state == PERFFIX_771) return isa_row;
  return {.shown = true, .enabled = false, .greyed_tooltip = "Needs the Engine Performance Fix 7.7.1."};
}

}  // namespace twattila::attila64_plugin::perffix_module
