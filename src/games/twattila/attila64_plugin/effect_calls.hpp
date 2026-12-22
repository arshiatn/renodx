/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>
#include <xmmintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#include "battle_step.hpp"
#include "loader_api.h"
#include "patcher.hpp"
#include "sites.h"
#include "trampoline.hpp"

// Two calls of the game's effect update that Effects on All Cores (ROW_PARALLEL_EFFECTS) goes through, each a patch of
// its call's rel32 to a jump of ours near the game, with a value key of its own (plugin_block.h INI_PARTICLE_ADD,
// INI_EFFECT_TYPE_LIMIT). They are no sites of the row: whatever keeps one out leaves the row and the other as they are.
//
// With the update on all cores its threads queue at two locks of the loader's: one around every new particle, and one
// that an effect which touches more than itself holds for its whole update [measured: a volley's 28,000 new particles
// and 10,000 such effects a frame, 77 and 23 ms of the threads' time]. Both locks stay as they are, and so does the
// loader's code; ours are the two calls in front of them. No official form exists for either [OURS].
// - The add (AddParticle): a new particle is a row of 48 bytes in a buffer that is counted up. The game's own function
//   reads the count, compares it with the buffer's size, stores it plus one and copies the row, which two threads at once
//   may not do; the loader's lock around it is what the threads queue at. Here the count goes up by a compare and swap
//   that never passes the size, and the row is copied after it, into a place that is this thread's alone. One call in
//   the game adds particles, so with ours in no add takes the other way: the two never run at once. The rows are read,
//   and the count set back to 0, on the main thread after the update has joined its threads (the walk's last call), and
//   nothing takes a row out before that.
// - The type (hooks.hpp EffectTypeEntry): the walk updates one effect type after the other, each on all cores or one
//   effect after the other by the game's own flag. In Automatic the main thread sets that flag per type: a type with few
//   effects costs more to hand out than to update, and one whose effects mostly update one at a time anyway (RunsAlone)
//   has little to hand out. A wrong choice costs time only: on all cores every effect still passes the loader's guards.
namespace twattila::attila64_plugin::effect_calls {

// The game's add: node, particle; false when the buffer is full. It jumps through the node's pipeline's table.
inline constexpr uintptr_t GAME_ADD = 0x32ffa60;
using AddFn = bool(ATTILA64_GAME_CALL*)(uint8_t* node, const uint8_t* particle) noexcept;
inline constexpr size_t NODE_PIPELINE = 0x228;
// The one pipeline whose add was read: its table, whose slot +0x40 is the function above.
inline constexpr uintptr_t PIPELINE_TABLE = 0x3c641f0;
inline constexpr size_t PIPELINE_BUFFER = 0x28;
inline constexpr size_t BUFFER_SIZE = 0x14;  // a uint32_t, in rows
inline constexpr size_t BUFFER_ROWS = 0x18;
inline constexpr size_t BUFFER_COUNT = 0x20;  // a uint32_t
inline constexpr size_t ROW_BYTES = 48;
inline constexpr size_t PARTICLE_ROW = 0x38;  // where a particle holds its row

// An effect type's effects: this many (sites.h EFFECT_TYPE_COUNT) pairs of an effect and its reference count.
inline constexpr size_t TYPE_EFFECTS = 0x30;
inline constexpr size_t TYPE_EFFECT_BYTES = 16;
// An effect, and an emitter of it, as UpdatesAlone reads them.
inline constexpr std::array<size_t, 2> EFFECT_TRACKING = {0x10, 0x18};  // pointers, in use while another effect follows it
inline constexpr size_t EFFECT_EMITTER_COUNT = 0x7c;                    // a uint32_t
inline constexpr size_t EFFECT_EMITTERS = 0x80;                         // pointers to emitters
inline constexpr uintptr_t PLAIN_EMITTER_TABLE = 0x3c5f750;             // the camera-facing particles' emitter
inline constexpr size_t EMITTER_CONTROL = 0x18;
inline constexpr size_t CONTROL_DESCRIPTION = 0xa8;
// Per description three uint32_t: its event links, and the lengths of its two sounds' names.
inline constexpr std::array<size_t, 3> DESCRIPTION_LINKS = {0x40c, 0x380, 0x398};

// The game code each call stands on. The add: what reads the rows and empties the buffer, the append and the buffer's
// "is there room" behind the pipeline's table, and the one function that adds, up to its call. The type: the per-type
// update around its read of the flag (which the row's own offer checks, main.cpp), the emitters' loop of an effect's
// update and the description's place in an emitter.
inline constexpr std::array<battle_step::CodeRange, 8> ADD_RANGES = {{
    // The walk's last call reads and empties: its entry, the copy of the counted rows, the draw's test of the count,
    // where the count goes back to 0, and the walk's call of it.
    {.address = 0x34e10e0, .length = 0x1b, .hash = 0xc8681847040646e7},
    {.address = 0x34e1286, .length = 0x9c, .hash = 0x0ef9d30ae637f96b},
    {.address = 0x34e16b0, .length = 0x2b, .hash = 0x17e8de5c9f985a35},
    {.address = 0x34e1866, .length = 0x18, .hash = 0xe5d520b4ead47750},
    {.address = 0x32fc477, .length = 0x1b, .hash = 0xf1d635ce92ae2681},
    {.address = 0x34e1e40, .length = 0x4a, .hash = 0x464b830826ab147f},
    {.address = 0x34e1af0, .length = 0xe, .hash = 0x2eb8ac375c0deef5},
    {.address = 0x349ab50, .length = 0x10b, .hash = 0x1dc60991f03e6586},
}};
inline constexpr std::array<battle_step::TableWord, 2> ADD_WORDS = {{
    {.address = PIPELINE_TABLE + 0x38, .value = 0x34e1af0},
    {.address = PIPELINE_TABLE + 0x40, .value = 0x34e1e40},
}};
inline constexpr std::array<battle_step::CodeRange, 4> TYPE_RANGES = {{
    {.address = 0x34ad190, .length = 0x4e, .hash = 0xc174c90759acf5e1},
    {.address = 0x34ad1e5, .length = 0x208, .hash = 0xa27ccc3004611dec},
    {.address = 0x34b34ad, .length = 0xf8, .hash = 0xf8d3c6202d8b213e},
    {.address = 0x349ac60, .length = 0x5e, .hash = 0xd9d835f35ecaaa3b},
}};

struct Call {
  const char* name;
  Site site;
  std::span<const battle_step::CodeRange> ranges;
  std::span<const battle_step::TableWord> words;
  const char* code_line;  // battle_step::CheckCodeRanges' line
};
// The rel32 of `call GAME_ADD` in the one function that adds a particle.
inline constexpr Call ADD_CALL = {
    .name = "particle add",
    .site = {.address = 0x349ac5c,
             .length = sizeof(uint32_t),
             .row = ROW_PARALLEL_EFFECTS,
             .kind = SITE_PATCH,
             .window = {0x60, 0x48, 0x8b, 0xbb, 0xe8, 0x00, 0x00, 0x00, 0x4c, 0x8d, 0x34, 0x24,
                        0x4c, 0x89, 0xf6, 0xe8, 0x00, 0x4e, 0xe6, 0xff, 0xf3, 0x0f, 0x10, 0x44,
                        0x24, 0x18, 0xf3, 0x0f, 0x58, 0x44, 0x24, 0x1c, 0xf3, 0x0f, 0x10, 0x8b}},
    .ranges = ADD_RANGES,
    .words = ADD_WORDS,
    .code_line = "renodx_attila64: effect calls: particle add: game code differs (%#x+%#x)",
};
// The rel32 of the walk's `call` of the per-type update.
inline constexpr uintptr_t GAME_TYPE_UPDATE = 0x34ad190;
inline constexpr Call TYPE_CALL = {
    .name = "effect type",
    .site = {.address = 0x32fc34b,
             .length = sizeof(uint32_t),
             .row = ROW_PARALLEL_EFFECTS,
             .kind = SITE_PATCH,
             .window = {0x24, 0x50, 0x01, 0x00, 0x00, 0x48, 0x8b, 0x54, 0x24, 0x18, 0x48, 0x8b,
                        0x4c, 0x24, 0x10, 0xe8, 0x41, 0x0e, 0x1b, 0x00, 0x48, 0x8b, 0x74, 0x24,
                        0x70, 0x48, 0x83, 0xc6, 0x18, 0x48, 0x89, 0x74, 0x24, 0x70, 0x48, 0x3b}},
    .ranges = TYPE_RANGES,
    .words = {},
    .code_line = "renodx_attila64: effect calls: effect type: game code differs (%#x+%#x)",
};

// Our jump near the game, one per call: `jmp qword ptr [rip]` and the address behind it. It changes no register.
inline constexpr std::array<uint8_t, 6> JUMP = {0xff, 0x25, 0x00, 0x00, 0x00, 0x00};
inline constexpr size_t JUMP_BLOCK_BYTES = 16;
// One of them to `function`, whole, for a 5-byte jump or call of ours at `from`. `name`: the part in the log's words.
[[nodiscard]] inline Refusal PlaceJump(const LoaderApi& near_api, const char* name, uintptr_t function, uintptr_t from,
                                       uint8_t** placed) {
  auto* jump = static_cast<uint8_t*>(near_api.code_near_game(JUMP_BLOCK_BYTES));
  if (jump == nullptr || !trampoline::InJumpReach(from, reinterpret_cast<uintptr_t>(jump))) return REFUSAL_NO_MEMORY;
  std::array<uint8_t, JUMP.size() + sizeof(function)> bytes = {};
  std::ranges::copy(JUMP, bytes.begin());
  std::memcpy(bytes.data() + JUMP.size(), &function, sizeof(function));
  DWORD close_error = 0;
  if (!WriteNearCode(jump, bytes, &close_error)) return REFUSAL_WRITE_FAILED;
  if (close_error != 0) {
    near_api.log("renodx_attila64: effect calls: %s: its code near the game stays writable (error %lu)", name, close_error);
  }
  *placed = jump;
  return REFUSAL_NONE;
}

// Set at the game's start, before any game thread runs, once the game code has been checked again; until then, and
// without it, the add is the game's. Never changed while the game runs: one way for every add (above).
static std::atomic<bool> add_without_lock = false;

// Throws nothing, and is not noexcept: the compiler refuses a guaranteed tail call inside a noexcept function's scope.
static ATTILA64_GAME_CALL bool AddParticle(uint8_t* node, const uint8_t* particle) {
  auto* pipeline = battle_step::At<uint8_t*>(node, NODE_PIPELINE);
  if (!add_without_lock.load(std::memory_order_relaxed)
      || battle_step::At<uintptr_t>(pipeline, 0) != PIPELINE_TABLE) {
    [[clang::musttail]] return reinterpret_cast<AddFn>(GAME_ADD)(node, particle);
  }
  auto* buffer = battle_step::At<uint8_t*>(pipeline, PIPELINE_BUFFER);
  const uint32_t size = battle_step::At<uint32_t>(buffer, BUFFER_SIZE);
  uint8_t* rows = battle_step::At<uint8_t*>(buffer, BUFFER_ROWS);
  // Relaxed: the count only hands out places. What orders the rows' bytes before their reader is the update's own join.
  const std::atomic_ref<uint32_t> count(battle_step::At<uint32_t>(buffer, BUFFER_COUNT));
  uint32_t place = count.load(std::memory_order_relaxed);
  do {
    if (place >= size) return false;
  } while (!count.compare_exchange_weak(place, place + 1, std::memory_order_relaxed));
  // As the game's: the first particle of a buffer without memory is counted, then refused.
  if (rows == nullptr && place == 0) return false;
  for (size_t offset = 0; offset < ROW_BYTES; offset += sizeof(__m128)) {
    _mm_storeu_ps(reinterpret_cast<float*>(rows + (size_t{place} * ROW_BYTES) + offset),
                  _mm_loadu_ps(reinterpret_cast<const float*>(particle + PARTICLE_ROW + offset)));
  }
  return true;
}
static_assert(std::atomic_ref<uint32_t>::is_always_lock_free);

// Whether an effect updates one at a time with the others even on all cores, by what the loader's guard says of its own
// rule (its public source): anything but plain camera-facing emitters, or a followed effect, an event that starts another
// effect, a sound. The guard also asks for a missing emitter; here none can be, the game's own update reads every one.
[[nodiscard]] static bool UpdatesAlone(uint8_t* effect) noexcept {
  for (const size_t tracking : EFFECT_TRACKING) {
    if (battle_step::At<const void*>(effect, tracking) != nullptr) return true;
  }
  auto* const* emitters = battle_step::At<uint8_t* const*>(effect, EFFECT_EMITTERS);
  for (uint8_t* emitter : std::span(emitters, battle_step::At<uint32_t>(effect, EFFECT_EMITTER_COUNT))) {
    if (battle_step::At<uintptr_t>(emitter, 0) != PLAIN_EMITTER_TABLE) return true;
    auto* control = battle_step::At<uint8_t*>(emitter, EMITTER_CONTROL);
    auto* description = ((control != nullptr) ? battle_step::At<uint8_t*>(control, CONTROL_DESCRIPTION) : nullptr);
    if (description == nullptr) return true;
    for (const size_t links : DESCRIPTION_LINKS) {
      if (battle_step::At<uint32_t>(description, links) != 0) return true;
    }
  }
  return false;
}
// Whether most of the `effects` of `type` update one at a time: asked of up to ALONE_SAMPLES of them, evenly over the
// list. Emitters, events and sounds are the type's, but what follows what is each effect's own. A hint for the time it
// takes, never what makes an update safe.
inline constexpr uint32_t ALONE_SAMPLES = 8;
[[nodiscard]] static bool RunsAlone(uint8_t* type, uint32_t effects) noexcept {
  auto* list = battle_step::At<uint8_t*>(type, TYPE_EFFECTS);
  const uint32_t samples = std::min(effects, ALONE_SAMPLES);
  uint32_t alone = 0;
  for (uint32_t sample = 0; sample < samples; ++sample) {
    const size_t index = size_t{sample} * effects / samples;
    alone += (UpdatesAlone(battle_step::At<uint8_t*>(list, index * TYPE_EFFECT_BYTES)) ? 1 : 0);
  }
  return alone * 2 > samples;
}

}  // namespace twattila::attila64_plugin::effect_calls
