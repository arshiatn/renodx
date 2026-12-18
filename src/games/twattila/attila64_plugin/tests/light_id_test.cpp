/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The light identity row without a game (hooks.hpp ROW_LIGHT_ID, d_r1942_1216 5.3 R4 item 4): its four hooks as
// shipped on fake originals. The fake definition submit calls the animated submit's hook, which calls the plain
// submit's hook twice, as the game's calls reach the hooked entries. Checked: every call passed on with its arguments
// and result; no row while the add-on does not want the row; the rows' kind, tag, place bits, reach, flags and
// caller with the outermost entry winning; the frame rows; an add-on whose Callbacks end before light_row gets none;
// the test arm's window file (LightIdLog) as the frame clears open and close it, in the current folder.
// light_id_test.exe; exit code = failures.

#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <span>
#include <string>
#include <vector>

#include "../hooks.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

// What the fake originals got, and the rows the add-on got.
struct GameCalls {
  uint32_t clears = 0;
  uint32_t plains = 0;
  uint32_t animated = 0;
  uint32_t definitions = 0;
  bool arguments_ok = true;
};
GameCalls game_calls;
std::vector<LightIdRow> rows_seen;

constexpr std::array<float, 3> COLOUR = {1.f, 0.5f, 0.25f};
constexpr uintptr_t QUALITY = 0xffffff02;  // a whole register: only its low byte is the row's
constexpr uintptr_t FALLOFF = 0x100000000;  // a whole register whose low dword is 0: no falloff
constexpr uintptr_t FLAG = 0x7;
constexpr uintptr_t PLAIN_RESULT = 0xabc0;
constexpr uintptr_t ANIMATED_RESULT = 0xdef0;
// The animated submit's parameters, by definition number (the game's node table).
std::array<std::array<float, 20>, 4> definition_params = {};
// A place outside every stack.
std::array<float, 3> static_place = {10.f, 20.f, 30.f};

ATTILA64_GAME_CALL void GameClear(uint8_t* node) noexcept {
  ++game_calls.clears;
  game_calls.arguments_ok = game_calls.arguments_ok && node != nullptr;
}

ATTILA64_GAME_CALL uintptr_t GamePlain(uint8_t* node, const float* place, const float* colour, float reach,
                                       uintptr_t quality, uintptr_t falloff, uintptr_t flag) noexcept {
  ++game_calls.plains;
  game_calls.arguments_ok = game_calls.arguments_ok && node != nullptr && place != nullptr && colour == COLOUR.data()
                            && reach > 0.f && quality == QUALITY && (falloff == FALLOFF || falloff == 1) && flag == FLAG;
  return PLAIN_RESULT + game_calls.plains;
}

// The game's animated submit: the flicker scales the reach, the place goes on unchanged; two lights here.
ATTILA64_GAME_CALL uintptr_t GameAnimated(uint8_t* node, const void* params, const float* place, float first,
                                          float second, float third, uintptr_t flag) noexcept {
  ++game_calls.animated;
  game_calls.arguments_ok =
      game_calls.arguments_ok && params != nullptr && first == 1.f && second == 2.f && third == 3.f && flag == FLAG;
  LightPlainEntry(node, place, COLOUR.data(), 4.f * second, QUALITY, FALLOFF, flag);
  LightPlainEntry(node, place, COLOUR.data(), 4.f * third, QUALITY, FALLOFF, flag);
  return ANIMATED_RESULT;
}

ATTILA64_GAME_CALL uintptr_t GameDefinition(uint8_t* node, uintptr_t definition, const float* place, float first,
                                            float second, uintptr_t flag) noexcept {
  ++game_calls.definitions;
  return LightAnimatedEntry(node, definition_params[static_cast<uint32_t>(definition)].data(), place, first, second,
                            3.f, flag);
}

void OnRow(const LightIdRow& row) noexcept { rows_seen.push_back(row); }

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain() {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  originals[LABEL_LIGHT_FRAME_ENTRY] = reinterpret_cast<void*>(&GameClear);
  originals[LABEL_LIGHT_PLAIN_ENTRY] = reinterpret_cast<void*>(&GamePlain);
  originals[LABEL_LIGHT_ANIMATED_ENTRY] = reinterpret_cast<void*>(&GameAnimated);
  originals[LABEL_LIGHT_DEFINITION_ENTRY] = reinterpret_cast<void*>(&GameDefinition);
  const Callbacks callbacks = {.light_row = &OnRow};
  block.callbacks.store(&callbacks);
  std::array<uint8_t, 0x300> node = {};
  // The hooks as the game reaches them, through a pointer: a hook the compiler inlines here would take wmain's own
  // return address as its caller's.
  volatile LightFrameFn frame_hook = reinterpret_cast<LightFrameFn>(&LightFrameEntry);
  volatile LightPlainFn plain_hook = reinterpret_cast<LightPlainFn>(&LightPlainEntry);
  volatile LightAnimatedFn animated_hook = reinterpret_cast<LightAnimatedFn>(&LightAnimatedEntry);
  volatile LightDefinitionFn definition_hook = reinterpret_cast<LightDefinitionFn>(&LightDefinitionEntry);
  const auto clear = [&] { frame_hook(node.data()); };
  const auto bits = [](const float* place) {
    std::array<uint32_t, 3> place_bits = {};
    std::memcpy(place_bits.data(), place, sizeof(place_bits));
    return place_bits;
  };
  const auto quality_flags = (static_cast<uint32_t>(static_cast<uint8_t>(QUALITY)) << LIGHT_ROW_QUALITY_SHIFT);

  // Not wanted: every call passed on, no row.
  std::array<float, 3> stack_place = {1.f, 2.f, 3.f};
  clear();
  const uintptr_t plain_result = plain_hook(node.data(), stack_place.data(), COLOUR.data(), 5.f, QUALITY, FALLOFF, FLAG);
  const uintptr_t definition_result = definition_hook(node.data(), 2, static_place.data(), 1.f, 2.f, FLAG);
  Expect(rows_seen.empty() && game_calls.clears == 1 && game_calls.plains == 3 && game_calls.animated == 1
             && game_calls.definitions == 1 && plain_result == PLAIN_RESULT + 1 && definition_result == ANIMATED_RESULT
             && game_calls.arguments_ok && light_frames.load() == 1,
         "not wanted: each call passed on with its arguments and result, no row, the clear counted");

  // Wanted: a frame row, then one row a plain submit with the outermost entry's kind and tag.
  block.hooks_wanted.store(RowBit(ROW_LIGHT_ID));
  clear();
  plain_hook(node.data(), stack_place.data(), COLOUR.data(), 5.f, QUALITY, FALLOFF, FLAG);
  animated_hook(node.data(), definition_params[1].data(), static_place.data(), 1.f, 2.f, 3.f, FLAG);
  definition_hook(node.data(), 3, static_place.data(), 1.f, 2.f, FLAG);
  plain_hook(node.data(), static_place.data(), COLOUR.data(), 6.f, QUALITY, 1, FLAG);
  const auto node_address = reinterpret_cast<uintptr_t>(node.data());
  const auto row_is = [&](size_t index, uint32_t entry, uint64_t tag, const float* place, float reach, uint32_t flags) {
    if (index >= rows_seen.size()) return false;
    const LightIdRow& row = rows_seen[index];
    return row.entry == entry && row.submit_frame == 2 && row.tag == tag && row.place_bits == bits(place)
           && row.reach_bits == std::bit_cast<uint32_t>(reach) && row.node == node_address
           && row.place_address == reinterpret_cast<uintptr_t>(place)
           && (row.flags & ~LIGHT_ROW_PLACE_ON_STACK) == flags && row.thread == GetCurrentThreadId()
           && row.caller_offset != 0;
  };
  const bool on_stack = (rows_seen.size() > 1 && (rows_seen[1].flags & LIGHT_ROW_PLACE_ON_STACK) != 0);
  const bool static_off_stack = std::ranges::none_of(std::span(rows_seen).subspan(std::min<size_t>(rows_seen.size(), 2)),
                                                      [](const LightIdRow& row) {
                                                        return (row.flags & LIGHT_ROW_PLACE_ON_STACK) != 0;
                                                      });
  Expect(rows_seen.size() == 7 && rows_seen[0].entry == LIGHT_ENTRY_FRAME && rows_seen[0].submit_frame == 2
             && rows_seen[0].node == node_address && rows_seen[0].tag == 0 && rows_seen[0].reach_bits == 0,
         "wanted: the clear's frame row first, its submit frame the clears so far");
  Expect(row_is(1, LIGHT_ENTRY_PLAIN, 0, stack_place.data(), 5.f, quality_flags) && on_stack && static_off_stack,
         "wanted: a plain submit's row, tag 0, the place's bits, the reach, the quality's low byte; a place on the "
         "thread's stack flagged, a static one not");
  const auto params_tag = reinterpret_cast<uintptr_t>(definition_params[1].data());
  Expect(row_is(2, LIGHT_ENTRY_ANIMATED, params_tag, static_place.data(), 8.f, quality_flags)
             && row_is(3, LIGHT_ENTRY_ANIMATED, params_tag, static_place.data(), 12.f, quality_flags)
             && rows_seen[2].caller_offset == rows_seen[3].caller_offset
             && rows_seen[2].caller_offset != rows_seen[1].caller_offset,
         "wanted: an animated submit's two rows carry its parameters' address and its own caller");
  Expect(row_is(4, LIGHT_ENTRY_DEFINITION, 3, static_place.data(), 8.f, quality_flags)
             && row_is(5, LIGHT_ENTRY_DEFINITION, 3, static_place.data(), 12.f, quality_flags)
             && rows_seen[4].caller_offset == rows_seen[5].caller_offset
             && rows_seen[4].caller_offset != rows_seen[2].caller_offset,
         "wanted: a submit by definition names both inner calls' rows (the outermost entry wins)");
  Expect(row_is(6, LIGHT_ENTRY_PLAIN, 0, static_place.data(), 6.f, quality_flags | LIGHT_ROW_FALLOFF)
             && light_caller.entry == LIGHT_ENTRY_PLAIN && game_calls.arguments_ok,
         "wanted: after the outer calls a plain submit is plain again; the falloff flag");
  Expect(std::ranges::none_of(rows_seen, [](const LightIdRow& row) { return (row.flags & LIGHT_ROW_CALLER_IN_GAME) != 0; }),
         "wanted: callers outside the game's range are not flagged as in the game");

  // An add-on built before light_row (its Callbacks end at pass_end): no row reaches it.
  rows_seen.clear();
  Callbacks old_callbacks = {.light_row = &OnRow};
  old_callbacks.bytes = offsetof(Callbacks, light_row);
  block.callbacks.store(&old_callbacks);
  clear();
  plain_hook(node.data(), static_place.data(), COLOUR.data(), 5.f, QUALITY, FALLOFF, FLAG);
  Expect(rows_seen.empty() && game_calls.arguments_ok, "an older add-on's Callbacks: light_row never called");
  block.callbacks.store(&callbacks);

  // The test arm: a window opens at the first clear that sees the row wanted, closes at the first that does not.
  std::array<wchar_t, LIGHT_LOG_PATH_CAPACITY> folder = {};
  const DWORD folder_length = GetCurrentDirectoryW(static_cast<DWORD>(folder.size() - 1), folder.data());
  folder[folder_length] = L'\\';
  light_log.folder = folder;
  light_log.rows =
      static_cast<LightIdRow*>(VirtualAlloc(nullptr, LIGHT_LOG_ROWS * sizeof(LightIdRow), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  const std::wstring file_path = std::wstring(folder.data()) + L"renodx_attila64_light_rows_1.bin";
  DeleteFileW(file_path.c_str());
  block.hooks_wanted.store(0);
  clear();
  block.hooks_wanted.store(RowBit(ROW_LIGHT_ID));
  rows_seen.clear();
  clear();
  definition_hook(node.data(), 0, static_place.data(), 1.f, 2.f, FLAG);
  clear();
  plain_hook(node.data(), stack_place.data(), COLOUR.data(), 5.f, QUALITY, FALLOFF, FLAG);
  block.hooks_wanted.store(0);
  clear();
  plain_hook(node.data(), stack_place.data(), COLOUR.data(), 5.f, QUALITY, FALLOFF, FLAG);
  std::vector<std::byte> file_bytes;
  if (const HANDLE file = CreateFileW(file_path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
      file != INVALID_HANDLE_VALUE) {
    LARGE_INTEGER size = {};
    GetFileSizeEx(file, &size);
    file_bytes.resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    ReadFile(file, file_bytes.data(), static_cast<DWORD>(file_bytes.size()), &read, nullptr);
    CloseHandle(file);
  }
  LightLogHeader header = {};
  if (file_bytes.size() >= sizeof(header)) {
    std::memcpy(&header, file_bytes.data(), sizeof(header));
  }
  Expect(header.magic == LIGHT_LOG_MAGIC && header.version == LIGHT_LOG_VERSION && header.row_bytes == sizeof(LightIdRow)
             && header.window == 1 && header.rows == rows_seen.size() && header.rows == 5 && header.dropped == 0
             && header.game_lo == GAME_LO && file_bytes.size() == sizeof(header) + (header.rows * sizeof(LightIdRow))
             && std::memcmp(file_bytes.data() + sizeof(header), rows_seen.data(), rows_seen.size() * sizeof(LightIdRow)) == 0
             && !light_log.open.load() && Logged("renodx_attila64: light id: window 1, 5 rows (0 past the log's room) written to"),
         "test arm: the window's file holds the rows the add-on got, in order, between the two clears");
  DeleteFileW(file_path.c_str());

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
