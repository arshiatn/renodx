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
#include <span>
#include <string>
#include <string_view>

#include "../../utils/detour.hpp"
#include "../../utils/log.hpp"
#include "../../utils/settings.hpp"
#include "../twrome2/engine_tweaks.hpp"

// Dead Unit Detail (Warhammer, Warhammer II), as Attila's (twattila/graphics_hooks.hpp OnImposterDistance) and Pharaoh's
// (twpharaohdynasties/dead_units.hpp): a dead soldier's imposter distance x the slider. Both games test it in the
// per-soldier update, the soldier's flags bit 0 set for the living (they follow the unit's alpha, the dead fade by
// themselves):
// - Warhammer II (Warhammer2.exe, file +0x228a79c): inlined as Pharaoh's: the soldier in r15, its flags at +0x148 (read at
//   +0x228a196), its distance in xmm0, then comiss xmm0, xmm7 (the camera's distance); jae: 3D. Detours moves that comiss
//   and jae into its trampoline; the stub scales first, then runs them.
// - Warhammer (Warhammer.exe, file +0x575694): Attila's form, a function (+0x597b70) with this one call: the soldier in
//   rsi, its flags at +0x138 (read at +0x5755ed). The stub takes the call's place: it calls the game's function, scales
//   what it returned, then goes back behind the call.
// The game's threads run on while the bytes change (Hook).
// Another build or another mod's bytes: nothing found, nothing written. test/tw_dead_units runs both on the shipped code.
namespace twwarhammer2::dead_units {

struct Game {
  std::string_view pattern;  // from the soldier's mount (null: on foot) to the test
  size_t place;              // the bytes Detours takes, from the pattern's start
  std::span<const uint8_t> stub;
  bool call;  // `place` is a call: the stub's second pointer is the function it calls, its third the place behind it
};

// The stubs. SCALE_OFFSET the scale, then the pointers: Detours' (the game's place until the commit, its trampoline after
// it), the called function, the place behind the call.
inline constexpr size_t SCALE_OFFSET = 40;
inline constexpr size_t TRAMPOLINE_OFFSET = 48;
inline constexpr size_t FUNCTION_OFFSET = 56;
inline constexpr size_t BEHIND_OFFSET = 64;

inline constexpr uint8_t WARHAMMER_2_STUB[] = {
    0x41, 0xF6, 0x87, 0x48, 0x01, 0x00, 0x00, 0x01,  // +0 test byte ptr [r15 + 0x148], 1
    0x75, 0x08,                                      // +8 jnz +18 (living)
    0xF3, 0x0F, 0x59, 0x05, 0x16, 0x00, 0x00, 0x00,  // +10 mulss xmm0, [scale]
    0xFF, 0x25, 0x18, 0x00, 0x00, 0x00,              // +18 jmp [trampoline] (the game's comiss; jae)
};
inline constexpr uint8_t WARHAMMER_STUB[] = {
    0xFF, 0x15, 0x32, 0x00, 0x00, 0x00,              // +0 call [function]
    0xF6, 0x86, 0x38, 0x01, 0x00, 0x00, 0x01,        // +6 test byte ptr [rsi + 0x138], 1
    0x75, 0x08,                                      // +13 jnz +23 (living)
    0xF3, 0x0F, 0x59, 0x05, 0x11, 0x00, 0x00, 0x00,  // +15 mulss xmm0, [scale]
    0xFF, 0x25, 0x23, 0x00, 0x00, 0x00,              // +23 jmp [behind]
};

inline constexpr Game WARHAMMER = {
    .pattern =
        "48 8B 86 D8 00 00 00 48 8B 8E C8 00 00 00 48 85 C0 75 0D F3 0F 10 96 F0 00 00 00 8B 56 14 EB 0F 48 8B 40 20 F3 0F "
        "10 90 F0 00 00 00 8B 50 14 E8 ?? ?? ?? ?? 44 0F 28 D0",
    .place = 47,
    .stub = WARHAMMER_STUB,
    .call = true,
};
inline constexpr Game WARHAMMER_2 = {
    .pattern =
        "49 8B 87 E8 00 00 00 49 8B 97 D8 00 00 00 48 85 C0 75 26 41 8B 47 14 F3 41 0F 10 87 00 01 00 00 F3 41 0F 5C C6 F3 "
        "0F 59 84 82 F4 03 00 00 F3 0F 58 84 82 E0 03 00 00 EB 26 48 8B 40 28 8B 48 14 F3 0F 10 80 00 01 00 00 F3 41 0F 5C "
        "C6 F3 0F 59 84 8A F4 03 00 00 F3 0F 58 84 8A E0 03 00 00 0F 2F C7 0F 83 ?? ?? ?? ??",
    .place = 95,
    .stub = WARHAMMER_2_STUB,
    .call = false,
};

namespace internal {

static uint8_t* stub = nullptr;  // while the hook is in (the memory stays after it: a soldier update may still be in it)
static std::atomic<float>* scale = nullptr;  // in the stub
static bool searched = false;

// The hook as Detours takes it: the pointer it moves to the trampoline is the stub's own slot.
// CALLER_GUARANTEES_QUIESCENCE: no soldier is updated at the first presents nor once the game let its device go (the
// detach). Stopping the threads instead can hang the game: Detours allocates after it stopped the first one, which may
// hold the heap's lock.
inline std::array<renodx::utils::detour::Function, 1> Hook() {
  return {renodx::utils::detour::Function(reinterpret_cast<void**>(stub + TRAMPOLINE_OFFSET), static_cast<void*>(stub),
                                          renodx::utils::detour::ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE)};
}

inline std::string Install(const tw::engine_tweaks::Sections& sections, const Game& game) {
  uint8_t* match = tw::engine_tweaks::FindPattern(sections.code, game.pattern);
  if (match == nullptr) return "dead units: the game's code was not found";
  uint8_t* place = match + game.place;
  DWORD size = 0;
  auto* memory = static_cast<uint8_t*>(DetourAllocateRegionWithinJumpBounds(place, &size));
  if (memory == nullptr) return "dead units: no memory near the game's code";
  std::memcpy(memory, game.stub.data(), game.stub.size());
  std::memcpy(memory + TRAMPOLINE_OFFSET, &place, sizeof(place));
  if (game.call) {
    uint8_t* behind = place + 5;
    int32_t distance = 0;
    std::memcpy(&distance, place + 1, sizeof(distance));
    uint8_t* function = behind + distance;
    std::memcpy(memory + FUNCTION_OFFSET, &function, sizeof(function));
    std::memcpy(memory + BEHIND_OFFSET, &behind, sizeof(behind));
  }
  scale = new (memory + SCALE_OFFSET) std::atomic<float>(1.f);
  FlushInstructionCache(GetCurrentProcess(), memory, BEHIND_OFFSET + sizeof(place));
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

// Every present: patches the game once (the result appended to `status`), then the slider.
inline void Update(const Game& game, float dead_scale, renodx::utils::settings::Setting* status) {
  if (!internal::searched) {
    internal::searched = true;
    const std::string result = internal::Install(tw::engine_tweaks::ModuleSections(GetModuleHandleW(nullptr)), game);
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

}  // namespace twwarhammer2::dead_units
