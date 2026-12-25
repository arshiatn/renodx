/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <new>
#include <string>
#include <string_view>

#include "../../utils/detour.hpp"
#include "../../utils/log.hpp"
#include "../../utils/settings.hpp"
#include "../twrome2/engine_tweaks.hpp"

// Dead Unit Detail (R-2485), Pharaoh's form (twpharaohdynasties/dead_units.hpp): Warhammer3.exe inlines the imposter test in the
// per-soldier update (file +0x30657d1). The soldier's display state is in rsi, its flags at +0x178: bit 0 set for the living
// (+0x30473ee: they follow the unit's alpha, the dead fade by themselves, as in Pharaoh and Warhammer II). Its imposter
// distance is in xmm0 (the display's for its size, +0x460, plus (random - 0.5) x the fade width, +0x474; a mounted
// soldier's from its mount), then comiss xmm0, xmm9 (the camera's distance); jae: the full model. Below it the soldier
// takes its imposter model, where its unit has one (the game's variant packs hold them, the game's newer units too). A third
// way in (file +0x306576f) brings a constant 1000000 instead: the full model at any slider. That
// comiss and jae go through Detours to a stub that first multiplies a dead soldier's distance by the slider, then runs
// them. The game's threads run on while the 6 bytes change (Hook).
// Another build or another mod's bytes: nothing found, nothing written.
// test/tw_warhammer3_dead_units runs the hook on the shipped code.
namespace twwarhammer3::dead_units {

namespace internal {

constexpr std::string_view PATTERN =
    "48 8B 86 E8 00 00 00 48 8B 56 70 48 85 C0 75 27 8B 86 60 01 00 00 F3 0F 10 86 20 01 00 00 F3 41 0F 5C C5 F3 0F 59 "
    "84 82 74 04 00 00 F3 0F 58 84 82 60 04 00 00 EB 29 48 8B 40 38 F3 0F 10 80 20 01 00 00 8B 88 60 01 00 00 F3 41 0F "
    "5C C5 F3 0F 59 84 8A 74 04 00 00 F3 0F 58 84 8A 60 04 00 00 41 0F 2F C1 73 ??";
// comiss xmm0, xmm9; jae: Detours' jump to the stub.
constexpr size_t TEST_OFFSET = 96;

// The stub (Detours' detour). The trampoline's address follows at TRAMPOLINE_OFFSET (Detours' pointer: the game's comiss
// until the commit, the trampoline after it), the scale at SCALE_OFFSET.
constexpr std::array<uint8_t, 23> STUB = {
    0xF6, 0x86, 0x78, 0x01, 0x00, 0x00, 0x01,        // +0 test byte ptr [rsi + 0x178], 1
    0x75, 0x08,                                      // +7 jnz +17 (living)
    0xF3, 0x0F, 0x59, 0x05, 0x0F, 0x00, 0x00, 0x00,  // +9 mulss xmm0, [scale]
    0xFF, 0x25, 0x01, 0x00, 0x00, 0x00,              // +17 jmp [trampoline] (the game's comiss; jae)
};
constexpr size_t TRAMPOLINE_OFFSET = 24;
constexpr size_t SCALE_OFFSET = 32;

static uint8_t* stub = nullptr;  // while the hook is in (the memory stays after it: a soldier update may still be in it)
static std::atomic<float>* scale = nullptr;  // in the stub

// The hook as Detours takes it: the pointer it moves to the trampoline is the stub's own slot.
// CALLER_GUARANTEES_QUIESCENCE: no soldier is updated at the first presents nor once the game let its device go (the
// detach). Stopping the threads instead can hang the game: Detours allocates after it stopped the first one, which may
// hold the heap's lock.
inline std::array<renodx::utils::detour::Function, 1> Hook() {
  return {renodx::utils::detour::Function(reinterpret_cast<void**>(stub + TRAMPOLINE_OFFSET), static_cast<void*>(stub),
                                          renodx::utils::detour::ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE)};
}

inline std::string Install(const tw::engine_tweaks::Sections& sections) {
  uint8_t* match = tw::engine_tweaks::FindPattern(sections.code, PATTERN);
  if (match == nullptr) return "dead units: the game's code was not found";
  uint8_t* game_test = match + TEST_OFFSET;
  DWORD size = 0;
  auto* memory = static_cast<uint8_t*>(DetourAllocateRegionWithinJumpBounds(game_test, &size));
  if (memory == nullptr) return "dead units: no memory near the game's code";
  std::memcpy(memory, STUB.data(), STUB.size());
  std::memcpy(memory + TRAMPOLINE_OFFSET, &game_test, sizeof(game_test));
  scale = new (memory + SCALE_OFFSET) std::atomic<float>(1.f);
  FlushInstructionCache(GetCurrentProcess(), memory, SCALE_OFFSET + sizeof(float));
  stub = memory;
  try {
    renodx::utils::detour::Install(Hook());
  } catch (const std::exception& error) {
    stub = nullptr;
    scale = nullptr;
    return std::string("dead units: the game's code could not be patched (") + error.what() + ")";
  }
  return "dead units patched";
}

}  // namespace internal

// Every present: patches Warhammer3.exe once (the result appended to `status`), then the slider.
inline void Update(float dead_scale, bool* installed, renodx::utils::settings::Setting* status) {
  if (!*installed) {
    *installed = true;
    const std::string result = internal::Install(tw::engine_tweaks::ModuleSections(GetModuleHandleW(nullptr)));
    status->label += "; " + result;
    renodx::utils::log::i("[Total War] Graphics: ", result);
  }
  // Beside running code: written only when it changed.
  if (internal::scale != nullptr && internal::scale->load(std::memory_order_relaxed) != dead_scale) {
    internal::scale->store(dead_scale, std::memory_order_relaxed);
  }
}

// Addon detach: the game's code back (the stub stays: a soldier update may still be in it).
inline void Uninstall() {
  if (internal::stub == nullptr) return;
  try {
    renodx::utils::detour::Uninstall(internal::Hook());
  } catch (const std::exception& error) {
    renodx::utils::log::w(std::string("[Total War] Graphics: dead units: the game's code could not be put back (") + error.what() + ")");
    return;
  }
  internal::stub = nullptr;
}

}  // namespace twwarhammer3::dead_units
