/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The plugin's sites against the game file itself: maps the Linux build's load segments at their addresses (read and
// write; made executable only where the game's code runs, and from then on: the fatigue lookup's page from the default
// start's init (each DLL init with the memo on probes the lookup), later the sprite site's and the hand-over points'
// code), applies the loader's stack-check rewrite, and checks the build id and every site's window, the hook, the
// patch or the mid-function stub through the fake loader, controls that must be refused, the shadow row's
// instructions, the rest pack's call, the grass and sprite rows' layout facts and camera getters, each engine value's
// static constructor call (tweaks.h: the object, its name and its default), and the built DLL's init.
// elf_sites_test.exe <renodx_attila64.dll> <game ELF> [-mutant M-SQq]; SKIPPED (exit 77, reported by build.ps1 as not
// run) without the ELF or when the game's range is taken. -mutant M-SQq moves one square root site by a byte: the
// sites' own check must then fail (its control, run by hand).

#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <functional>
#include <initializer_list>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../fatigue_memo.h"
#include "../game_code.hpp"
#include "../hooks.hpp"
#include "../loader_api.h"
#include "../patcher.hpp"
#include "../pose_multiply.hpp"
#include "../sound_guard.hpp"
#include "../trampoline.hpp"
#include "../tweaks.h"
#include "../tweaks.hpp"
#include "fake_loader.hpp"

namespace {

uint32_t soldier_runs_differs_lines = 0;
uint32_t soldier_runs_jump_lines = 0;
void CountSoldierRunsLines(const char* format, ...) noexcept {
  const std::string_view line(format);
  soldier_runs_differs_lines += (line == "renodx_attila64: soldier runs: game code differs (%#x+%#x)") ? 1 : 0;
  soldier_runs_jump_lines +=
      (line == "renodx_attila64: soldier runs: the jump at %#x goes to code that is not a prefetch (%#llx)") ? 1 : 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  // First, before anything else can map there.
  if (!ReserveGame(PAGE_READWRITE)) {
    std::printf("SKIPPED: the game range 0x400000..0x527d000 is taken\n");
    return EXIT_SKIPPED;
  }
  if (argc < 3) {
    std::printf("SKIPPED: elf_sites_test.exe <renodx_attila64.dll> <game ELF>\n");
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[2], &image); mapped != 0) return mapped;

  char exe_dir[MAX_PATH];
  GetModuleFileNameA(nullptr, exe_dir, MAX_PATH);
  *std::strrchr(exe_dir, '\\') = '\0';
  // The second copy's case below writes a ReShade.ini beside this exe for one init: a run that ended in between left
  // it, and with it the first init here would read that case's key.
  DeleteFileA((std::string(exe_dir) + "\\ReShade.ini").c_str());
  LoaderApi api = MakeApi(exe_dir, image.end);
  loader = &api;
  const auto at = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };

  // The build itself is the DLL's to check: its init on this file below accepts it, and a last copy refuses the
  // file with one byte of its build id changed.
  Expect(image.end == GAME_HI_MIN, "the last load segment ends where sites.h says");

  const auto word_at = [&](uintptr_t address) {
    uint32_t word = 0;
    std::memcpy(&word, at(address), sizeof(word));
    return word;
  };
  // The square root sites (sites.h SQRT_CALLS, SQRT_TAIL_JUMPS): the game's file holds a call rel32 or a jmp rel32 to
  // the import's PLT entry at each one, the entry jumps through the import's slot, each table rises and they share no
  // address, and no site's bytes lie in game code that another part of the plugin compares or hashes.
  {
    constexpr uint32_t SQRT_SITE_BYTES = game_code::SQRT_CALL_BYTES.size();
    std::vector<uint32_t> calls(SQRT_CALLS.begin(), SQRT_CALLS.end());
    if (argc > 4 && std::wcscmp(argv[3], L"-mutant") == 0 && std::wcscmp(argv[4], L"M-SQq") == 0) {
      ++calls.front();
      std::printf("  mutant M-SQq is in\n");
    }
    const auto branches_to_entry = [&](std::span<const uint32_t> sites, uint8_t opcode) {
      return std::ranges::all_of(sites, [&](uint32_t address) {
        return *at(address) == opcode && address + SQRT_SITE_BYTES + word_at(address + 1) == SQRT_PLT;
      });
    };
    Expect(branches_to_entry(calls, 0xe8) && branches_to_entry(SQRT_TAIL_JUMPS, 0xe9),
           "sqrt sites: the game's file holds a call rel32 at each call site and a jmp rel32 at each tail jump, to "
           "the import's PLT entry");
    Expect(std::memcmp(at(SQRT_PLT), SQRT_PLT_BYTES.data(), SQRT_PLT_BYTES.size()) == 0 && SQRT_PLT_BYTES[0] == 0xff
               && SQRT_PLT_BYTES[1] == 0x25 && SQRT_PLT + SQRT_PLT_BYTES.size() + word_at(SQRT_PLT + 2) == SQRT_GOT,
           "sqrt sites: the PLT entry is a jmp through the import's slot");
    const auto rises = [](std::span<const uint32_t> sites) {
      return std::ranges::adjacent_find(sites, std::ranges::greater_equal()) == sites.end();
    };
    Expect(rises(SQRT_CALLS) && rises(SQRT_TAIL_JUMPS)
               && std::ranges::none_of(SQRT_TAIL_JUMPS,
                                       [](uint32_t address) { return std::ranges::binary_search(SQRT_CALLS, address); }),
           "sqrt sites: each table rises and the two share no address");
    const auto outside = [&](uint32_t lo, uint32_t hi) {
      const auto clear = [lo, hi](uint32_t address) { return address + SQRT_SITE_BYTES <= lo || address >= hi; };
      return std::ranges::all_of(SQRT_CALLS, clear) && std::ranges::all_of(SQRT_TAIL_JUMPS, clear);
    };
    bool outside_ours = true;
    for (const battle_step::ContactRange& range : battle_step::CONTACT_RANGES) {
      outside_ours = outside_ours && outside(range.start, range.start + range.size);
    }
    for (const auto& ranges : {std::span<const battle_step::CodeRange>(battle_step::CODE_RANGES),
                               std::span<const battle_step::CodeRange>(hand_over::CODE_RANGES),
                               std::span<const battle_step::CodeRange>(node_clears::CODE_RANGES),
                               std::span<const battle_step::CodeRange>(particle_ahead::CODE_RANGES),
                               effect_calls::ADD_CALL.ranges, effect_calls::TYPE_CALL.ranges,
                               std::span<const battle_step::CodeRange>(formation_sort::CODE_RANGES),
                               std::span<const battle_step::CodeRange>(steady_shadows::CODE_RANGES),
                               std::span<const battle_step::CodeRange>(soldiers_out_of_view::CODE_RANGES),
                               std::span<const battle_step::CodeRange>(early_sort::CODE_RANGES),
                               std::span<const battle_step::CodeRange>(ground_tiles::CODE_RANGES),
                               std::span<const battle_step::CodeRange>(pack_window::SCENE_VIEWS_CODE),
                               std::span<const battle_step::CodeRange>(UNIT_COPY_CODE_RANGES),
                               std::span<const battle_step::CodeRange>(soldier_runs::CODE_RANGES)}) {
      for (const battle_step::CodeRange& range : ranges) {
        outside_ours = outside_ours && outside(range.address, range.address + range.length);
      }
    }
    for (const HeldRange& range : HELD_RANGES) {
      outside_ours = outside_ours && outside(range.lo, range.hi);
    }
    for (const Site& site : SITES) {
      outside_ours = outside_ours && outside(site.address - SITE_MARGIN, site.address + site.length + SITE_MARGIN);
    }
    // The ranges with tables of their own: the sound guard's (sound_guard.hpp), the step pieces row's (step_pieces.hpp)
    // and the grass draw's code that init and the game's start hash (hooks.hpp GRASS_DRAW_NO_LOD_BYTES). A later commit that compares or hashes game code
    // adds its range here.
    for (const auto& ranges : {std::span<const SoundRange>(SOUND_RANGES), std::span<const SoundRange>(STEP_PIECES_RANGES)}) {
      for (const SoundRange& range : ranges) {
        outside_ours = outside_ours && outside(range.lo, range.hi);
      }
    }
    const uint32_t grass_draw = SITES[LABEL_GRASS_DRAW_ENTRY].address;
    outside_ours = outside_ours && grass_draw == 0x33f3e00 && outside(grass_draw, grass_draw + GRASS_DRAW_NO_LOD_BYTES);
    Expect(outside_ours, "sqrt sites: none lies in a contact range, a code range, a held range, a site's window, a "
                         "sound guard range, a step pieces range or the grass draw's hashed code");
    std::printf("  sqrt sites: %zu calls, %zu tail jumps\n", SQRT_CALLS.size(), SQRT_TAIL_JUMPS.size());
  }
  // The camera cut row's facts (hooks.hpp CameraChangeEntry), read from the game's file: the bytes at each place the hook
  // stands on.
  {
    const auto holds = [&](uint32_t address, std::initializer_list<uint8_t> bytes) {
      return std::equal(bytes.begin(), bytes.end(), at(address));
    };
    Expect(SITES[LABEL_CAMERA_CHANGE_ENTRY].address == 0xb6c190 && word_at(0x383cde0 + 0x2f8) == 0xb6c190,
           "camera cut, K1: the site is the update in the change object's own table");
    // cmp byte [rbx + 0x16c], 0; je +7; xor eax, eax; jmp to the end; the stop: mov byte [rdi + 0x16c], 1; ret.
    Expect(holds(0xb6c1eb, {0x80, 0xbb, 0x6c, 0x01, 0x00, 0x00, 0x00, 0x74, 0x07, 0x31, 0xc0, 0xe9})
               && 0xb6c1f6 + 5 + word_at(0xb6c1f7) == 0xb6c95f
               && holds(0xbad300, {0xc6, 0x87, 0x6c, 0x01, 0x00, 0x00, 0x01, 0xc3}) && CAMERA_CHANGE_STOPPED == 0x16c,
           "camera cut, K2: a stopped object answers no before it moves");
    // mov eax, [rbx + 0x1d8]; test eax, eax. The time: 0 from the constructor, added to at the end, below the duration
    // = still running (seta al).
    Expect(holds(0xb6c217, {0x8b, 0x83, 0xd8, 0x01, 0x00, 0x00, 0x85, 0xc0}) && CAMERA_CHANGE_METHOD == 0x1d8
               && holds(0xb6ba7d, {0xc7, 0x83, 0xe0, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00})
               && holds(0xb6c941, {0xf3, 0x0f, 0x58, 0x83, 0xe0, 0x01, 0x00, 0x00, 0xf3, 0x0f, 0x11, 0x83, 0xe0, 0x01, 0x00, 0x00})
               && holds(0xb6c951, {0xf3, 0x0f, 0x10, 0x8b, 0xdc, 0x01, 0x00, 0x00, 0x0f, 0x2e, 0xc8, 0x0f, 0x97, 0xc0})
               && CAMERA_CHANGE_TIME == 0x1e0,
           "camera cut, K3: the method, and a time that is 0 before the first update alone");
    // movss [rbx + 0x1c], xmm0; the caller: call [rax + 0x2f8]; test al, al; jne past the target camera's taking.
    Expect(holds(0xb6c911, {0xf3, 0x0f, 0x11, 0x43, 0x1c}) && holds(0xb6c8f0, {0xf3, 0x0f, 0x10, 0x43, 0x10})
               && CAMERA_CHANGE_PLACE == 0x10 && CAMERA_CHANGE_TARGET == 0x1c
               && holds(0xb82784, {0xff, 0x90, 0xf8, 0x02, 0x00, 0x00, 0x84, 0xc0, 0x0f, 0x85})
               && 0xb8278c + 6 + word_at(0xb8278e) == 0xb82851,
           "camera cut, K4: the place and the target, and a caller that takes the target camera after a no");
  }
  // The formation sort row's facts (formation_sort.hpp), read from the game's file.
  {
    const uint32_t entry = SITES[LABEL_FORMATION_SORT_ENTRY].address;
    constexpr uint32_t CALLER = 0x7102e3;
    uint32_t callers = 0;
    for (uint32_t address = 0x40a400; address + 5 <= 0x37832b0; ++address) {
      callers += (((*at(address) == 0xe8 || *at(address) == 0xe9) && address + 5 + word_at(address + 1) == entry) ? 1 : 0);
    }
    Expect(callers == 1 && *at(CALLER) == 0xe8 && CALLER + 5 + word_at(CALLER + 1) == entry,
           "formation sort, F1: one call in the whole code reaches the sort");
    // Its caller: the full form's limit (movss xmm0, [rip + ..] at 0x7102ce) is the largest float; the two costs of an
    // empty pair on its stack are 0 and the largest float; passes = 1 minus the form's flag (mov r8d, eax; xor r8d, 1).
    Expect(word_at(0x7102ce + 8 + word_at(0x7102ce + 4)) == 0x7f7fffff && word_at(0x7100c3 + 7) == 0
               && word_at(0x7100ce + 7) == 0x7f7fffff && *at(0x7102bc) == 0x41 && *at(0x7102bf) == 0x01,
           "formation sort, F2: the full form comes without a limit and without a number of passes");
    // The cost's two constants, and the switch that ties a man's offset to the place's row (mov cl, [rip + ..]).
    Expect(word_at(0x75a401 + 8 + word_at(0x75a401 + 4)) == 0x3f800000 && word_at(0x75a439 + 8 + word_at(0x75a439 + 4)) == 0x3f000000
               && 0x790c93 + 6 + word_at(0x790c93 + 2) == formation_sort::OFFSET_BY_ROW,
           "formation sort, F3: 1 and 0.5 in the cost, the row switch's address");
    // The bearing in a soldier's table and in the cost's call of it, and the table of directions in the position function.
    Expect(word_at(0x37ce980 + (formation_sort::MAN_BEARING_SLOT * 8)) == 0x7e4bb0 && word_at(0x75a3ed + 2) == 0xb0
               && word_at(0x790d43 + 5) == formation_sort::DIRECTIONS && word_at(0x790d56 + 5) == formation_sort::DIRECTIONS + 4,
           "formation sort, F4: the bearing's slot and the direction table");
  }
  // The steady shadow maps row's facts (steady_shadows.hpp), read from the game's file.
  {
    for (const auto& [label, caller] : {std::pair{LABEL_STEADY_SPLITS, 0x30e573au}, std::pair{LABEL_STEADY_LIGHT_CAMERA, 0x30e5c32u}}) {
      uint32_t callers = 0;
      for (uint32_t address = 0x40a400; address + 5 <= 0x37832b0; ++address) {
        callers += (((*at(address) == 0xe8 || *at(address) == 0xe9) && address + 5 + word_at(address + 1) == SITES[label].address) ? 1 : 0);
      }
      Expect(callers == 1 && *at(caller) == 0xe8 && caller + 5 + word_at(caller + 1) == SITES[label].address,
             "steady shadows, S1: one call in the whole code reaches each hook, both in the view's per-frame function");
    }
    constexpr std::array<std::array<float, 4>, 3> WIDTHS = {{{60.f, 180.f, 0.f, 0.f}, {30.f, 90.f, 210.f, 0.f}, {30.f, 90.f, 210.f, 450.f}}};
    bool widths = true;
    for (size_t level = 0; level < WIDTHS.size(); ++level) {
      for (size_t map = 0; map < level + 2; ++map) {
        widths = widths && word_at(steady_shadows::SPLIT_WIDTHS + (16 * level) + (4 * map)) == std::bit_cast<uint32_t>(WIDTHS[level][map]);
      }
    }
    Expect(widths, "steady shadows, S2: the battle's widths, 240, 330 and 780 m in all");
    Expect(word_at(0x3be2900 + (steady_shadows::PROJECTION_SLOT * 8)) == 0x30115b0, "steady shadows, S3: a camera's projection");
    // The view's per-frame function, the one caller of both hooked functions, stands in two classes' tables: the sun's view
    // and the smoke's. The interface's 3D portraits have a view of a third class, whose own function makes their light camera.
    uint32_t tables = 0;
    for (uint32_t address = 0x3785000; address < 0x3d00000; address += 8) {
      tables += ((word_at(address) == 0x30e5340 && word_at(address + 4) == 0) ? 1 : 0);
    }
    Expect(tables == 2, "steady shadows, S4: two classes run the hooked functions");
  }
  // Soldiers Out of View's facts (soldiers_out_of_view.hpp), read from the game's file: the loop over the soldiers asks, no
  // one else, and the scene's table holds the question where the row's code asks it a second time.
  {
    const Site& site = SITES[LABEL_SOLDIER_VIEW_ENTRY];
    uint32_t callers = 0;
    for (uint32_t address = 0x40a400; address + 5 <= 0x37832b0; ++address) {
      callers += (((*at(address) == 0xe8 || *at(address) == 0xe9) && address + 5 + word_at(address + 1) == site.address) ? 1 : 0);
    }
    Expect(callers == 1 && *at(0xa53305) == 0xe8 && 0xa53305 + 5 + word_at(0xa53305 + 1) == site.address,
           "soldiers out of view, V1: one call in the whole code reaches the hook");
    Expect(word_at(0x3be7210 + (soldiers_out_of_view::SCENE_QUESTION_SLOT * 8)) == 0x30b5110,
           "soldiers out of view, V2: the scene's question in its table");
  }
  // Every hooked function lives: a call, a jump or a stored address in the game's file leads to it. A hook on one that the
  // game never runs passes every other test and does nothing.
  {
    std::vector<std::pair<uint32_t, uint32_t>> ways;  // a hook's address, how many ways lead to it
    for (const Site& site : SITES) {
      if (site.kind == SITE_HOOK) ways.emplace_back(site.address, 0);
    }
    ways.emplace_back(SITES[LABEL_SOLDIER_VIEW_ENTRY].address + 1, 0);  // the planted one: nothing leads into a function's middle
    std::ranges::sort(ways);
    const auto count = [&](uint32_t target) {
      const auto found = std::ranges::lower_bound(ways, target, {}, &std::pair<uint32_t, uint32_t>::first);
      if (found != ways.end() && found->first == target) ++found->second;
    };
    for (uint32_t address = 0x40a400; address + 6 <= image.end; ++address) {
      const uint8_t opcode = *at(address);
      if (opcode == 0xe8 || opcode == 0xe9) {
        count(address + 5 + word_at(address + 1));
      } else if (opcode == 0x0f && (*at(address + 1) & 0xf0) == 0x80) {
        count(address + 6 + word_at(address + 2));
      }
      count(word_at(address));
    }
    for (const auto& [address, found] : ways) {
      const bool planted = address == SITES[LABEL_SOLDIER_VIEW_ENTRY].address + 1;
      if ((found == 0) != planted) std::printf("  hook %#x: %u ways lead to it\n", address, found);
      Expect((found == 0) == planted, "every hooked function has a caller or a stored address in the game's file");
    }
  }
  // The step pieces row's facts (step_pieces.hpp), read from the game's file.
  {
    const Site& site = SITES[LABEL_STEP_PIECES_FETCH];
    bool hashes = true;
    for (const SoundRange& range : STEP_PIECES_RANGES) {
      uint64_t hash = 0xcbf29ce484222325;
      for (uint32_t address = range.lo; address < range.hi; ++address) {
        if (address >= range.field && address < range.field + sizeof(uint32_t)) continue;
        hash = (hash ^ *at(address)) * 0x100000001b3;
      }
      hashes = hashes && hash == range.hash;
    }
    Expect(hashes && sound_guard::DifferingRanges(STEP_PIECES_RANGES) == 0,
           "step pieces, F1: the two ranges hash as sites.h says");
    Expect(*at(site.address - 1) == 0xe8 && site.address + site.length + word_at(site.address) == hand_over::FETCH_ENTRY
               && std::memcmp(at(hand_over::FETCH_ENTRY), hand_over::FETCH_ENTRY_BYTES.data(), hand_over::FETCH_ENTRY_BYTES.size())
                      == 0
               && STEP_PIECES_RANGES[1].lo == hand_over::FETCH_ENTRY + hand_over::FETCH_ENTRY_BYTES.size(),
           "step pieces, F2: the site is the rel32 of a call of the fetch, whose range starts behind its first five bytes");
    // The loop asks for the group in r13 until its count is 0: mov ecx, [r13 + 8]; test ecx, ecx; je <behind the loop>
    // in front of it, mov eax, [r13 + 8]; test eax, eax; jne <the loop> at its end, and mov rbp, rax; test rbp, rbp behind
    // the call. The fetch takes two arguments: mov ebp, esi; mov r15, rdi.
    constexpr std::array<uint8_t, 8> LOOP_FRONT = {0x41, 0x8b, 0x4d, 0x08, 0x85, 0xc9, 0x74, 0x6d};
    constexpr std::array<uint8_t, 8> LOOP_END = {0x41, 0x8b, 0x45, 0x08, 0x85, 0xc0, 0x75, 0x98};
    constexpr std::array<uint8_t, 6> BEHIND_CALL = {0x48, 0x89, 0xc5, 0x48, 0x85, 0xed};
    constexpr std::array<uint8_t, 5> FETCH_ARGUMENTS = {0x89, 0xf5, 0x49, 0x89, 0xff};
    Expect(std::memcmp(at(0x5dfbc3), LOOP_FRONT.data(), LOOP_FRONT.size()) == 0
               && std::memcmp(at(0x5dfc30), LOOP_END.data(), LOOP_END.size()) == 0
               && std::memcmp(at(site.address + site.length), BEHIND_CALL.data(), BEHIND_CALL.size()) == 0
               && std::memcmp(at(0x6e88f7), FETCH_ARGUMENTS.data(), FETCH_ARGUMENTS.size()) == 0,
           "step pieces, F3: the loop waits for the count of the group in r13, and rdx is no argument of the fetch");
  }
  // The sound guard row's facts (sound_guard.hpp), read from the game's file.
  {
    constexpr uint32_t TEXT_LO = 0x40a400;  // the file's code section
    constexpr uint32_t TEXT_HI = 0x37832b0;
    std::vector<Site> sound_sites;
    std::ranges::copy_if(SITES, std::back_inserter(sound_sites), [](const Site& site) { return site.row == ROW_SOUND_GUARD; });
    // F1: every 4-byte field of the code that, as a rel32, ends at the mix: the row's five, four after a call's opcode
    // and the first after a jmp's. F2: no such field from outside into the mix's body behind a call, jmp or jcc
    // opcode; the mix's address as a 4-byte value (an absolute operand, or the low half of an 8-byte pointer) nowhere
    // in the loaded file; no short jump from the 130 bytes around the mix into its body, but for byte pairs that are
    // another instruction's operand (the `and eax, 0x1c` in front of it: 83 e0 1c).
    std::vector<uint32_t> direct;
    size_t into_body = 0;
    size_t absolute = 0;
    for (uint32_t field = TEXT_LO; field + 4 <= TEXT_HI; ++field) {
      const uint32_t target = field + 4 + word_at(field);
      if (target == SOUND_MIX) {
        direct.push_back(field);
      }
      const bool outside_mix = field + 4 <= SOUND_MIX || field >= SOUND_MIX_END;
      const uint8_t opcode = *at(field - 1);
      if (outside_mix && target > SOUND_MIX && target < SOUND_MIX_END
          && (opcode == 0xe8 || opcode == 0xe9 || (*at(field - 2) == 0x0f && (opcode & 0xf0) == 0x80))) {
        ++into_body;
      }
    }
    for (uintptr_t address = GAME_LO; address + 4 <= image.end; ++address) {
      absolute += (word_at(address) == SOUND_MIX) ? 1 : 0;
    }
    size_t short_jumps = 0;
    for (uint32_t opcode_at = SOUND_MIX - 130; opcode_at < SOUND_MIX_END + 130; ++opcode_at) {
      if (opcode_at >= SOUND_MIX && opcode_at < SOUND_MIX_END) continue;
      const uint8_t opcode = *at(opcode_at);
      const uint32_t target = opcode_at + 2 + static_cast<int8_t>(*at(opcode_at + 1));
      if (((opcode & 0xf0) == 0x70 || opcode == 0xeb || (opcode >= 0xe0 && opcode <= 0xe3)) && target > SOUND_MIX
          && target < SOUND_MIX_END && *at(opcode_at - 1) != 0x83) {
        ++short_jumps;
      }
    }
    bool five_direct = direct.size() == sound_sites.size() && sound_sites.size() == 5;
    for (size_t index = 0; index < sound_sites.size() && five_direct; ++index) {
      five_direct = direct[index] == sound_sites[index].address
                    && *at(direct[index] - 1) == ((index == 0) ? 0xe9 : 0xe8);
    }
    Expect(five_direct, "sound, F1: exactly five direct references to the mix, the row's sites: one jmp, four calls");
    Expect(into_body == 0 && absolute == 0 && short_jumps == 0,
           "sound, F2: no branch from outside into the mix's body and its address nowhere as a value");
    // F3: each range's FNV-1a 64 without its field, from this test's own loop; the mix's is the design critic's own
    // number. F3b: a caller range ends with its field and starts more than a window's margin before it. (That each
    // starts at an instruction boundary is the generator's check, which decodes the function.)
    bool hashes = SOUND_RANGES.size() == 6 && SOUND_RANGES[0].hash == 0xef1978cfac273d70 && SOUND_RANGES[0].lo == SOUND_MIX
                  && SOUND_RANGES[0].hi == SOUND_MIX_END && SOUND_RANGES[0].field == SOUND_MIX_END;
    for (size_t index = 0; index < SOUND_RANGES.size(); ++index) {
      const SoundRange& range = SOUND_RANGES[index];
      uint64_t hash = 0xcbf29ce484222325;
      for (uint32_t address = range.lo; address < range.hi; ++address) {
        if (address >= range.field && address < range.field + sizeof(uint32_t)) continue;
        hash = (hash ^ *at(address)) * 0x100000001b3;
      }
      hashes = hashes && hash == range.hash
               && (index == 0
                   || (range.field == sound_sites[index - 1].address && range.hi == range.field + sizeof(uint32_t)
                       && range.field - range.lo > SITE_MARGIN));
    }
    Expect(hashes && sound_guard::DifferingRanges(SOUND_RANGES) == 0,
           "sound, F3: the six ranges hash as sites.h says, each caller range ends with its field and starts outside "
           "its window");
    // F4: the mix writes xmm2, rdx, rax and the flags before its first branch (xorps xmm2, xmm2; mov edx, edx;
    // lea rax, [rdi + rdx*4]; ucomiss xmm1, xmm2; jp), so on every path. With both gains zero it returns without
    // touching a buffer (0x36ff910 jne; 0x36ff912 ret).
    constexpr std::array<uint8_t, 13> MIX_HEAD = {0x0f, 0x57, 0xd2, 0x89, 0xd2, 0x48, 0x8d, 0x04, 0x97, 0x0f, 0x2e, 0xca, 0x7a};
    constexpr std::array<uint8_t, 4> MIX_ZERO_GAINS = {0x75, 0xa3, 0xf3, 0xc3};
    Expect(std::memcmp(at(SOUND_MIX), MIX_HEAD.data(), MIX_HEAD.size()) == 0
               && std::memcmp(at(0x36ff910), MIX_ZERO_GAINS.data(), MIX_ZERO_GAINS.size()) == 0,
           "sound, F4: the mix writes xmm2, rdx, rax and the flags before its first branch, and returns early for zero "
           "gains");
    // F5: the mix's 16-byte scratch (0x527c760): on each of its two paths four float stores, then the one load. And
    // every rip-relative operand of the code that points into the scratch (the mix's ten and five each of the three
    // functions behind it): in the code's order always four movss stores that cover the four floats, then one movaps
    // load of all 16 bytes, so no one reads a value the skipped mix would have left. The one field of the code that
    // only looks like such an operand is named. An operand with an immediate behind its disp32 (the store of a
    // constant: 1, 2 or 4 bytes) counts from the immediate's end: no other field points into the scratch that way.
    // Not scanned: an absolute address of the scratch (F2 scans the mix's own; 64-bit code reaches data rip-relative).
    constexpr uint32_t SCRATCH = 0x527c760;
    constexpr uint32_t SCRATCH_USERS_END = 0x36ffc17;  // behind the last load
    constexpr uint32_t NO_OPERAND = 0x13d061e;         // shr rdx, 3 (48 c1 ea 03)
    uint32_t scratch_stores = 0;
    uint32_t scratch_loads = 0;
    uint32_t stored_floats = 0;
    bool scratch_users_known = *at(NO_OPERAND) == 0x48 && *at(NO_OPERAND + 1) == 0xc1;
    for (uint32_t field = TEXT_LO; field + 4 <= TEXT_HI; ++field) {
      const uint32_t target = field + 4 + word_at(field);
      if (field == NO_OPERAND) continue;
      if (target < SCRATCH || target >= SCRATCH + 16) {
        for (const uint32_t immediate_bytes : {1u, 2u, 4u}) {
          scratch_users_known = scratch_users_known && target + immediate_bytes - SCRATCH >= 16;
        }
        continue;
      }
      // A disp32 behind a modrm byte without a base register.
      scratch_users_known = scratch_users_known && field >= SOUND_MIX && field + 4 <= SCRATCH_USERS_END
                            && (*at(field - 1) & 0xc7) == 0x05;
      if (*at(field - 4) == 0xf3 && *at(field - 3) == 0x0f && *at(field - 2) == 0x11) {
        ++scratch_stores;
        stored_floats |= 1u << ((target - SCRATCH) / sizeof(float));
        scratch_users_known = scratch_users_known && (target - SCRATCH) % sizeof(float) == 0;
      } else if (*at(field - 3) == 0x0f && *at(field - 2) == 0x28) {
        ++scratch_loads;
        scratch_users_known = scratch_users_known && target == SCRATCH && stored_floats == 0b1111;
        stored_floats = 0;
      } else {
        scratch_users_known = false;
      }
    }
    Expect(scratch_users_known && scratch_stores == 20 && scratch_loads == 5 && stored_floats == 0,
           "sound, F5: the code's 25 operands into the scratch are five runs of four float stores and one load, all in "
           "the mix and the three functions behind it");
    const auto rip_target = [&](uint32_t instruction, uint32_t length) {
      return instruction + length + word_at(instruction + length - 4);
    };
    bool scratch_written_first = true;
    for (const auto& path : {std::array<uint32_t, 5>{0x36ff817, 0x36ff82f, 0x36ff852, 0x36ff85a, 0x36ff862},
                             std::array<uint32_t, 5>{0x36ff8b9, 0x36ff8c1, 0x36ff8c9, 0x36ff8d1, 0x36ff8d9}}) {
      uint32_t stored = 0;
      for (size_t store = 0; store < 4; ++store) {
        // movss dword ptr [rip + disp32], xmm: f3 0f 11 /r
        scratch_written_first = scratch_written_first && *at(path[store]) == 0xf3 && *at(path[store] + 2) == 0x11;
        stored |= 1u << ((rip_target(path[store], 8) - SCRATCH) / sizeof(float));
      }
      // movaps xmm2, xmmword ptr [rip + disp32]: 0f 28 15
      scratch_written_first = scratch_written_first && stored == 0b1111 && *at(path[4]) == 0x0f && *at(path[4] + 1) == 0x28
                              && rip_target(path[4], 7) == SCRATCH;
    }
    Expect(scratch_written_first, "sound, F5: each path of the mix stores its scratch's four floats before it loads them");
    // F6: the tail-call site's function moves its arguments, computes the step and jumps: no push, no rsp change.
    constexpr std::array<uint8_t, 34> TAIL_FUNCTION = {0x48, 0x89, 0xf7, 0x48, 0x89, 0xd6, 0x0f, 0xb7, 0xd1, 0xf3, 0x0f, 0x2a,
                                                       0xda, 0xf3, 0x0f, 0x5c, 0xc8, 0xf3, 0x0f, 0x10, 0x15, 0x87, 0xc6, 0x08,
                                                       0x00, 0xf3, 0x0f, 0x5e, 0xd3, 0xf3, 0x0f, 0x59, 0xca, 0xe9};
    Expect(SOUND_RANGES[1].lo + TAIL_FUNCTION.size() == sound_sites[0].address
               && std::memcmp(at(SOUND_RANGES[1].lo), TAIL_FUNCTION.data(), TAIL_FUNCTION.size()) == 0,
           "sound, F6: the tail-call site's function is register moves, the step and the jmp, with no stack change");
    // F7: the voice-to-bus step forms both pointers as base + (16-bit frame count) x (4 x channel): a null base at
    // 1024 frames stays below 64 KB for 16 channels (15 x 4096 = 61440). movzx edi, word [rbp + 0x10] ...
    // movzx esi, word [rbx + 0x58]; lea rax, [r12*4]; ...; imul rdi, rax; add rdi, [rbp]; imul rsi, rax;
    // add rsi, [rbx + 0x48]; call.
    constexpr std::array<uint8_t, 4> FRAMES_SOURCE = {0x0f, 0xb7, 0x7d, 0x10};
    constexpr std::array<uint8_t, 12> FRAMES_DESTINATION = {0x0f, 0xb7, 0x73, 0x58, 0x4a, 0x8d, 0x04, 0xa5, 0x00, 0x00, 0x00, 0x00};
    constexpr std::array<uint8_t, 17> POINTERS = {0x48, 0x0f, 0xaf, 0xf8, 0x48, 0x03, 0x7d, 0x00, 0x48,
                                                  0x0f, 0xaf, 0xf0, 0x48, 0x03, 0x73, 0x48, 0xe8};
    Expect(std::memcmp(at(SOUND_RANGES[2].lo), FRAMES_SOURCE.data(), FRAMES_SOURCE.size()) == 0
               && std::memcmp(at(0x36fbb18), FRAMES_DESTINATION.data(), FRAMES_DESTINATION.size()) == 0
               && std::memcmp(at(0x36fbb2c), POINTERS.data(), POINTERS.size()) == 0
               && 0x36fbb2c + POINTERS.size() == sound_sites[1].address && 15 * 4 * 1024 < sound_guard::NULL_PARTITION_END,
           "sound, F7: the voice-to-bus step's pointers are base + 16-bit frames x 4 x channel");
  }
  // The rigid part sites' gate reads the open submit's TLS slot, which the init takes (main.cpp).
  soldier_id::state.submit_slot = TlsAlloc();
  Expect(soldier_id::state.submit_slot < TLS_MINIMUM_AVAILABLE, "a TLS slot among the thread's own 64");
  for (const Site& site : SITES) {
    std::printf("  site %s %#x\n", LABEL_WORDS[site.label], site.address);
    Expect(CheckSite(site, FOREIGN).refusal == REFUSAL_NONE, "the site's window is the game's");
    const uint32_t window_last = site.address + site.length + SITE_MARGIN - 1;
    for (const uint32_t address : {site.address - SITE_MARGIN, site.address + site.length - 1, window_last}) {
      *at(address) ^= 1;
      Expect(CheckSite(site, FOREIGN).refusal != REFUSAL_NONE, "control: one byte changed in the window");
      *at(address) ^= 1;
    }
    // Not for a data site: its window is all zero, the same one byte on. Its address is proven below, by the game's
    // two instructions that name it.
    if (site.kind != SITE_DATA) {
      Site moved = site;
      ++moved.address;
      Expect(CheckSite(moved, FOREIGN).refusal != REFUSAL_NONE, "control: the site moved by one");
    }

    AppliedSite applied;
    if (site.kind == SITE_DATA) {
      const uint32_t value = 16;
      ApplyData(site, reinterpret_cast<const uint8_t*>(&value), &applied);
      Expect(applied.applied && word_at(site.address) == value && SiteUnchanged(site, applied),
             "the data site's value is stored directly, snapshot matches");
      std::memset(at(site.address), 0, site.length);
      Expect(!SiteUnchanged(site, applied) && CheckSite(site, FOREIGN).refusal == REFUSAL_NONE,
             "the data site back at zero");
      continue;
    }
    if (site.kind == SITE_PATCH || site.kind == SITE_SLOT_CALL) {
      if (site.kind == SITE_SLOT_CALL) {
        // A list sort window: the two game functions it calls are held apart from it, whole.
        Expect(std::ranges::count(HELD_RANGES, site.label, &HeldRange::label) == 2
                   && std::ranges::all_of(HELD_RANGES, [&site](const HeldRange& range) {
                        return range.label != site.label
                               || (range.masked && HeldRangeUnchanged(range, false) && HeldRangeUnchanged(range, true));
                      }),
               "the list sort window's two game functions are held apart from it, with the game's bytes");
      }
      // Any other bytes do for the write and its way back.
      std::array<uint8_t, SITE_MAX_LENGTH> other = {};
      for (size_t index = 0; index < site.length; ++index) {
        other[index] = static_cast<uint8_t>(~site.window[SITE_MARGIN + index]);
      }
      Expect(ApplyPatch(api, site, other.data(), &applied) == REFUSAL_NONE && SiteUnchanged(site, applied)
                 && std::memcmp(at(site.address), other.data(), site.length) == 0,
             "the fake loader writes the patch site, snapshot matches");
      Expect(RevertPatch(api, site, &applied) && CheckSite(site, FOREIGN).refusal == REFUSAL_NONE, "the patch site put back");
      continue;
    }
    if (site.kind == SITE_CALL) {
      // The whole window in the game file, byte by byte (no decoder): fld dword [rsp + d] is d9 /0, fstp d9 /3,
      // fild word [rsp + d] df /0, each with an 8- or 32-bit offset; fpatan d9 f3, fsincos d9 fb. The table's words
      // are those offsets in the kernel's order, its end the window's. The call-only form sort_result: the 8-byte
      // load of [rsp + SORT_RESULT_SLOT] into xmm2, then a float load into xmm0 and one into xmm1 from one base. The
      // call-only form pb_ent: the two 16-byte loads of [r14 + 0x10] and [r14 + 0x20] into xmm0 and xmm1, all written.
      // The call-only form stlf_34f37f6: the 16-byte load of [r14] into xmm0 and its store to [rax], all written.
      // The call-only form sort_entry: the 8-byte loads of [rbx] into r12 and of [r15] into rax, all written.
      // The call-only forms stlf_dcd0eb, stlf_dcd785 and stlf_dcd83e: mulps xmm0, [rsp + d] and movaps [rsp + d], xmm0
      // with d = 0x50, 0xa0 and 0x90, all written.
      // A jump entry form (pb_u16, pb_ptr): push r15; push r14; push r12 or r13 at a function's entry, all written;
      // the window goes on to the function's end, which this walk does not decode: the held range's hashes pin it.
      const CallSite& call = *std::ranges::find(CALL_SITES, site.label, &CallSite::label);
      const HeldRange& range = *std::ranges::find(HELD_RANGES, site.label, &HeldRange::label);
      uint32_t cursor = site.address;
      constexpr int32_t NO_SLOT = INT32_MIN;
      const auto slot = [&](uint8_t reg_field, uint8_t first = 0xd9) {
        const uint8_t modrm = *at(cursor + 1);
        const uint8_t offset_kind = modrm >> 6;
        if (*at(cursor) != first || (offset_kind != 1 && offset_kind != 2) || ((modrm >> 3) & 7) != reg_field
            || (modrm & 7) != 4 || *at(cursor + 2) != 0x24) {
          return NO_SLOT;
        }
        const int32_t offset =
            ((offset_kind == 1) ? int32_t{static_cast<int8_t>(*at(cursor + 3))} : static_cast<int32_t>(word_at(cursor + 3)));
        cursor += ((offset_kind == 1) ? 4 : 7);
        return offset;
      };
      const auto opcode = [&](uint8_t second) {
        const bool found = *at(cursor) == 0xd9 && *at(cursor + 1) == second;
        cursor += 2;
        return found;
      };
      constexpr uint8_t FLD = 0;
      constexpr uint8_t FSTP = 3;
      bool shape = false;
      // A maths form's site: the call, the jmp short and its words. A call-only form's: its instructions' bytes.
      size_t written_bytes = 8 + (2 * size_t{call.word_count});
      if (call.form == FORM_ATAN2 || call.form == FORM_ATAN_I16 || call.form == FORM_ATAN2_LRINT) {
        const int32_t y = slot(FLD);
        const int32_t x = ((call.form == FORM_ATAN_I16) ? slot(FLD, 0xdf) : slot(FLD));
        const bool fpatan = opcode(0xf3);
        const int32_t result = slot(FSTP);
        shape = fpatan && call.word_count == 2 && y == call.words[0] && x == call.words[1] && result == y;
        if (call.form == FORM_ATAN2_LRINT) {
          // The atan2 window ends at plain_end; behind it the int tail on the same slots: movss xmm0, [rsp + y];
          // mulss xmm0, [rip + d] (the float at LRINT_SCALE_ADDRESS); movss [rsp + y], xmm0; fld dword [rsp + y];
          // fistp dword [rsp + x].
          const auto prefix = [&](uint8_t first, uint8_t second) {
            const bool found = *at(cursor) == first && *at(cursor + 1) == second;
            cursor += 2;
            return found;
          };
          const bool window_ends = cursor == call.plain_end;
          const bool load = prefix(0xf3, 0x0f) && slot(0, 0x10) == y;
          const bool multiply = prefix(0xf3, 0x0f) && *at(cursor) == 0x59 && *at(cursor + 1) == 0x05
                                && cursor + 6 + word_at(cursor + 2) == LRINT_SCALE_ADDRESS;
          cursor += 6;
          const bool store = prefix(0xf3, 0x0f) && slot(0, 0x11) == y;
          const int32_t converted = slot(FLD);
          const int32_t stored = slot(FSTP, 0xdb);
          shape = shape && window_ends && load && multiply && store && converted == y && stored == x;
        }
      } else if (call.form == FORM_SIN) {
        const int32_t in = slot(FLD);
        const bool fsin = opcode(0xfe);
        const int32_t result = slot(FSTP);
        shape = fsin && call.word_count == 1 && in == call.words[0] && result == in;
      } else if (call.form == FORM_PB_ENT) {
        constexpr std::array<uint8_t, 10> ENTRY_LOADS = {0x41, 0x0f, 0x10, 0x46, 0x10, 0x41, 0x0f, 0x10, 0x4e, 0x20};
        shape = std::memcmp(at(cursor), ENTRY_LOADS.data(), ENTRY_LOADS.size()) == 0 && call.word_count == 0;
        cursor += ENTRY_LOADS.size();
        written_bytes = ENTRY_LOADS.size();
      } else if (call.form == FORM_STLF_34F37F6) {
        constexpr std::array<uint8_t, 7> COPY = {0x41, 0x0f, 0x10, 0x06, 0x0f, 0x11, 0x00};
        shape = std::memcmp(at(cursor), COPY.data(), COPY.size()) == 0 && call.word_count == 0;
        cursor += COPY.size();
        written_bytes = COPY.size();
      } else if (FORM_JUMP_ENTRY[call.form]) {
        const std::array<uint8_t, 6> pushes = {0x41, 0x57, 0x41, 0x56, 0x41,
                                               static_cast<uint8_t>((call.form == FORM_PB_U16) ? 0x54 : 0x55)};
        shape = std::memcmp(at(cursor), pushes.data(), pushes.size()) == 0 && call.word_count == 0;
        cursor = call.window_end;
        written_bytes = pushes.size();
      } else if (call.form == FORM_SORT_ENTRY) {
        constexpr std::array<uint8_t, 6> ENTITY_LOADS = {0x4c, 0x8b, 0x23, 0x49, 0x8b, 0x07};
        shape = std::memcmp(at(cursor), ENTITY_LOADS.data(), ENTITY_LOADS.size()) == 0 && call.word_count == 0;
        cursor += ENTITY_LOADS.size();
        written_bytes = ENTITY_LOADS.size();
      } else if (call.form == FORM_STLF_DCD0EB || call.form == FORM_STLF_DCD785 || call.form == FORM_STLF_DCD83E) {
        struct Multiply {
          MathsForm form = FORM_COUNT;
          uint8_t length = 0;
          std::array<uint8_t, 16> bytes = {};
        };
        static constexpr std::array<Multiply, 3> MULTIPLIES = {{
            {.form = FORM_STLF_DCD0EB,
             .length = 10,
             .bytes = {0x0f, 0x59, 0x44, 0x24, 0x50, 0x0f, 0x29, 0x44, 0x24, 0x50}},
            {.form = FORM_STLF_DCD785,
             .length = 16,
             .bytes = {0x0f, 0x59, 0x84, 0x24, 0xa0, 0x00, 0x00, 0x00, 0x0f, 0x29, 0x84, 0x24, 0xa0, 0x00, 0x00, 0x00}},
            {.form = FORM_STLF_DCD83E,
             .length = 16,
             .bytes = {0x0f, 0x59, 0x84, 0x24, 0x90, 0x00, 0x00, 0x00, 0x0f, 0x29, 0x84, 0x24, 0x90, 0x00, 0x00, 0x00}},
        }};
        const Multiply& multiply = *std::ranges::find(MULTIPLIES, call.form, &Multiply::form);
        shape = std::memcmp(at(cursor), multiply.bytes.data(), multiply.length) == 0 && call.word_count == 0;
        cursor += multiply.length;
        written_bytes = multiply.length;
      } else if (call.form == FORM_SORT_RESULT) {
        constexpr std::array<uint8_t, 6> RESULT_LOAD = {0xf3, 0x0f, 0x7e, 0x54, 0x24, SORT_RESULT_SLOT};
        const bool result_load = std::memcmp(at(cursor), RESULT_LOAD.data(), RESULT_LOAD.size()) == 0;
        cursor += RESULT_LOAD.size();
        written_bytes = RESULT_LOAD.size();
        // movss xmmN, dword [base + d]: f3, no REX prefix or one with B alone, 0f 10, an 8- or 32-bit offset, and a
        // SIB byte without an index when the base's low bits are 4. The base register's number, else NO_SLOT.
        const auto float_load = [&](uint8_t xmm) {
          const uint8_t rex = (((*at(cursor + 1) & 0xf0) == 0x40) ? *at(cursor + 1) : uint8_t{0});
          const uint32_t opcode_at = cursor + ((rex != 0) ? 2 : 1);
          const uint8_t modrm = *at(opcode_at + 2);
          const uint8_t offset_kind = modrm >> 6;
          const bool sib = (modrm & 7) == 4;
          if (*at(cursor) != 0xf3 || (rex & 0x0e) != 0 || *at(opcode_at) != 0x0f || *at(opcode_at + 1) != 0x10
              || (offset_kind != 1 && offset_kind != 2) || ((modrm >> 3) & 7) != xmm
              || (sib && *at(opcode_at + 3) != 0x24)) {
            return NO_SLOT;
          }
          cursor = opcode_at + 3 + (sib ? 1 : 0) + ((offset_kind == 1) ? 1 : 4);
          return int32_t{(modrm & 7) | ((rex & 1) << 3)};
        };
        const int32_t first_base = float_load(0);
        const int32_t second_base = float_load(1);
        shape = result_load && first_base != NO_SLOT && first_base == second_base && call.word_count == 0;
      } else {
        const int32_t in = slot(FLD);
        const bool fsincos = opcode(0xfb);
        const int32_t cos = slot(FSTP);
        const int32_t sin = slot(FSTP);
        shape = call.form == FORM_SINCOS && fsincos && call.word_count == 3 && in == call.words[0]
                && cos == call.words[1] && sin == call.words[2];
      }
      Expect(shape && cursor == call.window_end && site.length == written_bytes && site.row == ROW_GAME_CODE,
             "the call site's window is the form's instructions on the table's slots, ending at the table's end");
      Expect(range.lo == site.address && range.hi == call.window_end && range.row == site.row
                 && HeldRangeUnchanged(range, false) && HeldRangeUnchanged(range, true),
             "the call site's held range is its whole window, with the game's bytes");
      // Any other bytes do for the write and its way back; the rest of the window is then held as the game's.
      std::array<uint8_t, SITE_MAX_LENGTH> other = {};
      for (size_t index = 0; index < site.length; ++index) {
        other[index] = static_cast<uint8_t>(~site.window[SITE_MARGIN + index]);
      }
      Expect(ApplyPatch(api, site, other.data(), &applied) == REFUSAL_NONE && SiteUnchanged(site, applied)
                 && HeldRangeUnchanged(range, true) && !HeldRangeUnchanged(range, false),
             "the fake loader writes the call site, snapshot matches, the window behind it is held");
      if (range.hi != site.address + site.length) {
        *at(range.hi - 1) ^= 1;
        Expect(!HeldRangeUnchanged(range, true), "control: one byte changed in the window behind the written bytes");
        *at(range.hi - 1) ^= 1;
      }
      Expect(RevertPatch(api, site, &applied) && CheckSite(site, FOREIGN).refusal == REFUSAL_NONE
                 && HeldRangeUnchanged(range, false),
             "the call site put back");
      continue;
    }
    if (site.kind == SITE_CHECK) {
      Expect(ApplyPatch(api, site, nullptr, &applied) == REFUSAL_NONE && SiteUnchanged(site, applied)
                 && std::memcmp(at(site.address), site.window.data() + SITE_MARGIN, site.length) == 0,
             "the check site is in with the game's bytes");
      continue;
    }
    if (site.kind == SITE_RAW_STUB) {
      // The plugin writes these with the loader's patch, not its hook: a jump, int3 behind it, and the way back.
      std::array<uint8_t, SITE_MAX_LENGTH> jump = {};
      jump.fill(0xcc);
      jump[0] = 0xe9;
      Expect(ApplyPatch(api, site, jump.data(), &applied) == REFUSAL_NONE && SiteUnchanged(site, applied)
                 && RevertPatch(api, site, &applied) && CheckSite(site, FOREIGN).refusal == REFUSAL_NONE,
             "the fake loader writes the stub's site, and the site is put back");
      continue;
    }
    if (site.kind == SITE_MID) {
      Expect(ApplyMidSite(api, site, reinterpret_cast<trampoline::MidHandler>(REPLACEMENTS[site.label]),
                          MID_SITE_GATES[site.label], &applied)
                 == REFUSAL_NONE,
             "the site's stub is built near the game and the fake loader writes the jump");
      // The stub's trampoline: the site's own bytes, then a jump back to the instruction after them.
      const auto* copied = static_cast<const uint8_t*>(applied.original);
      Expect(std::memcmp(copied, site.window.data() + SITE_MARGIN, site.length) == 0 && copied[site.length] == 0xe9
                 && reinterpret_cast<uintptr_t>(copied) + site.length + 5 + static_cast<int32_t>(word_at(reinterpret_cast<uintptr_t>(copied) + site.length + 1))
                        == site.address + site.length,
             "the stub runs the site's own bytes and jumps back behind them");
      Expect(std::all_of(at(site.address + 5), at(site.address + site.length), [](uint8_t byte) { return byte == 0xcc; }),
             "the site's bytes after the jump are int3");
    } else {
      Expect(api.hook(site.address, site.window.data() + SITE_MARGIN, site.length, REPLACEMENTS[site.label]) != nullptr,
             "the fake loader hooks the site");
    }
    Expect(*at(site.address) == 0xe9 && (site.kind != SITE_MID || SiteUnchanged(site, applied)),
           "the site jumps to ours (the mid-function site: its snapshot matches)");
    std::memcpy(at(site.address), site.window.data() + SITE_MARGIN, site.length);
    Expect(CheckSite(site, FOREIGN).refusal == REFUSAL_NONE, "the site restored");
  }

  // The animation pages' value in the game's own code: its one read, mov eax, [rip + rel32] then test eax, eax, and
  // the handler that takes its address, mov esi, imm32 then a jump.
  {
    constexpr uintptr_t PAGES_READ = 0x33f0316;
    constexpr uintptr_t PAGES_HANDLER = 0x3400b90;
    const Site& pages = SITES[LABEL_ANIM_PAGES];
    Expect(*at(PAGES_READ) == 0x8b && *at(PAGES_READ + 1) == 0x05
               && PAGES_READ + 6 + static_cast<int32_t>(word_at(PAGES_READ + 2)) == pages.address
               && *at(PAGES_READ + 6) == 0x85 && *at(PAGES_READ + 7) == 0xc0,
           "animation pages: the game's read of the value names the site's address");
    Expect(*at(PAGES_HANDLER) == 0xbe && word_at(PAGES_HANDLER + 1) == pages.address && *at(PAGES_HANDLER + 5) == 0xe9,
           "animation pages: the handler that stores the value takes the site's address");
    Expect(pages.kind == SITE_DATA && pages.row == ROW_ANIM_PAGES && pages.address + pages.length <= image.end
               && pages.address >= image.writable_lo && pages.address + pages.length <= image.writable_hi,
           "animation pages: the site lies in the game's writable data");
  }

  // The shadow row in the game's own code: each size is the immediate of a mov rax, imm64 that holds one float twice
  // (width and height: 2048, or Medium's 1024), each cascade number the immediate of a mov dword [r13 + disp32], imm32.
  for (const Site& site : SITES) {
    if (site.row != ROW_SHADOW_MAP) continue;
    if (IsShadowSizeSite(site)) {
      std::array<float, 2> size = {};
      std::memcpy(size.data(), at(site.address), sizeof(size));
      const float game_size = ((site.label == LABEL_SHADOW_SIZE_MEDIUM) ? 1024.f : 2048.f);
      Expect(*at(site.address - 2) == 0x48 && *at(site.address - 1) == 0xb8 && size[0] == game_size && size[1] == game_size,
             "shadow: a size site is a mov rax, imm64 of the game's size twice");
    } else {
      // A COUNT site writes the field Medium's first write does, an EXTRA site the second's (their disp32).
      const bool count_site = (site.label == LABEL_SHADOW_COUNT_HIGH || site.label == LABEL_SHADOW_COUNT_MAX);
      Expect(site.length == sizeof(uint32_t) && *at(site.address - 7) == 0x41 && *at(site.address - 6) == 0xc7
                 && *at(site.address - 5) == 0x85 && word_at(site.address) <= 4
                 && (count_site || site.label == LABEL_SHADOW_EXTRA_HIGH || site.label == LABEL_SHADOW_EXTRA_MAX)
                 && word_at(site.address - 4) == word_at(MEDIUM_CASCADES_ADDRESS + (count_site ? 3 : 14)),
             "shadow: a cascade site is the immediate of a mov dword [r13 + disp32], imm32, to Medium's field");
    }
  }
  // Medium's own cascade writes follow its size's two stores, end where the three settings' paths meet (High jumps
  // there), and are the numbers the row writes at High and Max.
  Expect(std::memcmp(at(MEDIUM_CASCADES_ADDRESS), MEDIUM_CASCADES.data(), MEDIUM_CASCADES.size()) == 0
             && word_at(MEDIUM_CASCADES_ADDRESS + MEDIUM_COUNT_OFFSET) == 2
             && word_at(MEDIUM_CASCADES_ADDRESS + MEDIUM_EXTRA_OFFSET) == 0
             && MEDIUM_CASCADES_ADDRESS
                    == SITES[LABEL_SHADOW_SIZE_MEDIUM].address + SITES[LABEL_SHADOW_SIZE_MEDIUM].length + 7 + 11
             && *at(0x30e46e7) == 0xeb
             && 0x30e46e7 + 2 + *at(0x30e46e8) == MEDIUM_CASCADES_ADDRESS + MEDIUM_CASCADES.size(),
         "shadow: Medium's own cascade writes are 2 and 0, where patcher.hpp says");
  // The rest pack's return address follows a call of the pack function.
  Expect(*at(REST_PACK_RETURN - 5) == 0xe8 && REST_PACK_RETURN + static_cast<int32_t>(word_at(REST_PACK_RETURN - 4)) == SITES[LABEL_PACK_ENTRY].address,
         "rest pack: its return address is right after a call of the pack site");
  // The soldier parts row in the game's own code (pkgbc_parts.md B6): the rigid model add's frame is its six pushes
  // (the first check site) and the locals its sub rsp takes, given back by its epilogue; its call of the model LOD
  // pick returns to RIGID_ADD_PICK_RETURN, in front of the second check site; each part function starts with a push
  // and its last byte is a ret.
  {
    const Site& prologue = SITES[LABEL_PARTS_PROLOGUE];
    constexpr std::array<uint8_t, 11> EPILOGUE_POPS = {0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d, 0xc3};
    const uint32_t after_pushes = prologue.address + prologue.length;
    Expect(*at(after_pushes) == 0x48 && *at(after_pushes + 1) == 0x81 && *at(after_pushes + 2) == 0xec
               && RIGID_ADD_FRAME == (6 * sizeof(uintptr_t)) + word_at(after_pushes + 3)
               && *at(0x33f3d69) == 0x48 && *at(0x33f3d6a) == 0x81 && *at(0x33f3d6b) == 0xc4
               && word_at(0x33f3d6c) == word_at(after_pushes + 3)
               && std::memcmp(at(0x33f3d70), EPILOGUE_POPS.data(), EPILOGUE_POPS.size()) == 0,
           "soldier parts: the rigid add's frame is six pushes and its sub rsp, as its epilogue gives them back");
    Expect(*at(RIGID_ADD_PICK_RETURN - 5) == 0xe8
               && RIGID_ADD_PICK_RETURN + static_cast<int32_t>(word_at(RIGID_ADD_PICK_RETURN - 4))
                      == SITES[LABEL_MODEL_LOD_ENTRY].address
               && RIGID_ADD_PICK_RETURN > prologue.address && RIGID_ADD_PICK_RETURN < 0x33f3d69,
           "soldier parts: the pick's return address follows the rigid add's call of the model LOD site");
    Expect(std::ranges::all_of(SOLDIER_PART_CALLERS, [&](const PartFunction& function) {
             return *at(function.address) == 0x55 && *at(function.address + function.bytes - 1) == 0xc3;
           }),
           "soldier parts: each part function's range starts with its push rbp and ends with its ret");
  }
  // The sprite shadows row in the game's own code (pkgbc_r01.md A4 / A8). The queue's entry is called through a table
  // word from two places, each right after its store of the shadow-only argument, the eighth (the second on the stack:
  // [rsp + 8] at the call, [rsp + 0x10] at the entry, where the guard reads it): 0 for a main-view sprite, 1 for a
  // shadow-only one. The builder keeps its state argument, ecx, in ebp and compares it with 3, the shadow pass, right
  // behind the site and once more; its three direct callers call the site.
  {
    uint64_t queue_word = 0;
    std::memcpy(&queue_word, at(0x3c3c190), sizeof(queue_word));
    constexpr std::array<uint8_t, 7> SHADOW_ONLY_STORE = {0xc7, 0x44, 0x24, 0x08, 0x00, 0x00, 0x00};
    Expect(queue_word == SITES[LABEL_SPRITE_SHADOWS].address
               && std::memcmp(at(0xa56f3e), SHADOW_ONLY_STORE.data(), 4) == 0 && word_at(0xa56f3e + 4) == 0
               && std::memcmp(at(0xa572c2), SHADOW_ONLY_STORE.data(), 4) == 0 && word_at(0xa572c2 + 4) == 1
               && *at(0xa56f69) == 0xff && *at(0xa56f6a) == 0xd0 && *at(0xa572ef) == 0xff && *at(0xa572f0) == 0xd0,
           "sprite shadows: the queue's two callers store the shadow-only argument, 0 and 1, where the guard reads it");
    constexpr std::array<uint8_t, 3> STATE_IS_SHADOW = {0x83, 0xfd, 0x03};  // cmp ebp, 3
    const uint32_t build = SITES[LABEL_SHADOW_BUILD].address;
    Expect(*at(0x32d95f1) == 0x89 && *at(0x32d95f2) == 0xcd
               && std::memcmp(at(0x32d95fc), STATE_IS_SHADOW.data(), STATE_IS_SHADOW.size()) == 0
               && std::memcmp(at(0x32d9d0f), STATE_IS_SHADOW.data(), STATE_IS_SHADOW.size()) == 0
               && std::ranges::all_of(std::array<uint32_t, 3>{0x337396a, 0x33739f9, 0x3373e19}, [&](uint32_t call) {
                    return *at(call) == 0xe8 && call + 5 + word_at(call + 1) == build;
                  }),
           "sprite shadows: the builder's state is ecx, 3 its shadow pass, and its three direct callers call the site");
    Expect(std::ranges::all_of(HELD_RANGES, [](const HeldRange& range) { return HeldRangeUnchanged(range, false); }),
           "every held range of sites.h is the game's");
  }

  // The grass and campaign tree rows in the game's own code: each instruction that holds a field offset the hooks and
  // model_lods.hpp read, the two camera getters' whole code, and the draw's code from its entry to its no-LOD return
  // (reads, the two getter calls and writes to its own frame only: what the hook's own early return stands on).
  struct CodeFact {
    uint32_t address;
    std::initializer_list<uint8_t> bytes;
    const char* what;
  };
  for (const CodeFact& fact : std::initializer_list<CodeFact>{
           {0x33fb1c5, {0xf3, 0x0f, 0x2a, 0x83, 0xd0, 0x00, 0x00, 0x00}, "grass update: the radius is an int at +0xd0"},
           {0x33fb27d, {0x8b, 0x83, 0xd0, 0x00, 0x00, 0x00, 0x0f, 0xaf, 0xc0}, "grass update: the cells get the radius squared"},
           {0x33fd634, {0x45, 0x8b, 0x66, 0x24}, "grass cell: the record count at +0x24"},
           {0x33fd660, {0x49, 0x8b, 0x56, 0x28}, "grass cell: the records at +0x28"},
           {0x33fd6e4, {0xf3, 0x0f, 0x59, 0x95, 0xd4, 0x00, 0x00, 0x00}, "grass cell: the bias is a float at +0xd4"},
           {0x33fd962, {0x48, 0x8b, 0xbd, 0xe8, 0x00, 0x00, 0x00}, "grass cell: the model node at +0xe8"},
           {0x33fd969, {0x48, 0x8b, 0x85, 0xf8, 0x00, 0x00, 0x00}, "grass cell: the slots at +0xf8"},
           {0x33fd97a, {0x42, 0x0f, 0xb6, 0x4c, 0x2a, 0xff, 0x8b, 0x04, 0x88}, "grass cell: a record's slot byte picks a uint32_t"},
           {0x33fd9ac, {0x49, 0x83, 0xc5, 0x12}, "grass cell: a record is 18 bytes"},
           {0x33fd9d0, {0x8b, 0x8f, 0xf4, 0x00, 0x00, 0x00}, "scrub: the slot count at +0xf4"},
           {0x33fd9e8, {0x4c, 0x8b, 0x87, 0xf8, 0x00, 0x00, 0x00}, "scrub: the slots at +0xf8 again"},
           {0x33f3e2f, {0x3b, 0x47, 0x34}, "grass draw: the node's model count at +0x34"},
           {0x33f3e34, {0x48, 0x8b, 0x4f, 0x38, 0x4c, 0x8b, 0x3c, 0xc1}, "grass draw: the node's models at +0x38"},
           {0x33f3e62, {0x48, 0x8b, 0x7d, 0x50, 0x48, 0x8b, 0x07, 0xff, 0x50, 0x58}, "grass draw: the scene at +0x50, its slot 0x58"},
           {0x33f3e77, {0xff, 0x91, 0x80, 0x00, 0x00, 0x00}, "grass draw: the camera's slot 0x80"},
           {0x33f3e80, {0x41, 0x8b, 0x47, 0x44}, "grass draw: the model's LOD count at +0x44"},
           {0x33f3ec9, {0xf3, 0x41, 0x0f, 0x10, 0x46, 0x18}, "grass draw: the instance's bias at +0x18"},
           {0x33f3ecf, {0xf3, 0x0f, 0x58, 0x87, 0x98, 0x0e, 0x00, 0x00}, "grass draw: the node's offset at +0xe98"},
           {0x33f3edb, {0x49, 0x8b, 0x4f, 0x48}, "grass draw: the model's LODs at +0x48"},
           {0x33f3ef4, {0xf3, 0x0f, 0x10, 0x4b, 0x50, 0x0f, 0x2e, 0xc8, 0x76, 0x06}, "grass draw: a LOD's distance at +0x50, above the key"},
           {0x33f3efe, {0x80, 0x7b, 0x5c, 0x00}, "grass draw: a LOD's enabled byte at +0x5c"},
           {0x33f42a2, {0x3b, 0x45, 0x34}, "campaign tree: the node's model count at +0x34"},
           {0x33f42a7, {0x48, 0x8b, 0x4d, 0x38, 0x4c, 0x8b, 0x2c, 0xc1}, "campaign tree: the node's models at +0x38"},
           {0x33f4436, {0x41, 0x8b, 0x45, 0x44}, "campaign tree: the model's LOD count at +0x44"},
           {0x33f4442, {0x49, 0x8b, 0x4d, 0x48}, "campaign tree: the model's LODs at +0x48"},
           {0x33f4454, {0xf3, 0x0f, 0x10, 0x45, 0x50}, "campaign tree: a LOD's distance at +0x50"},
           {0x33f445e, {0x80, 0x7d, 0x5c, 0x00}, "campaign tree: a LOD's enabled byte at +0x5c"},
           {0xa50411, {0x49, 0x8b, 0x85, 0xc8, 0x00, 0x00, 0x00}, "sprite: the soldier's display tables at +0xc8, in rax"},
           {0xa5045a, {0x48, 0x8d, 0x88, 0x70, 0x03, 0x00, 0x00, 0x48, 0x05, 0x80, 0x03, 0x00, 0x00, 0xeb, 0x2b},
            "sprite: the first size's distance at +0x370 in rcx, its fade width 0x10 on in rax"},
           {0xa50487, {0x48, 0x8d, 0x88, 0x7c, 0x03, 0x00, 0x00, 0x48, 0x05, 0x8c, 0x03, 0x00, 0x00, 0xf3, 0x0f, 0x58, 0x05},
            "sprite: the fourth size's two floats, then the constant added to the random value"},
           {0xa504a4, {0xf3, 0x0f, 0x11, 0x84, 0x24, 0xb0, 0x00, 0x00, 0x00}, "sprite: the game stores xmm0 right after the site"},
           {0xa50541, {0x41, 0x8a, 0x85, 0x1c, 0x01, 0x00, 0x00}, "sprite: the soldier's flags byte at +0x11c"},
           {0xa56725, {0x48, 0x89, 0xd3}, "sprite: the reader of the alive bit keeps the soldier's record (rdx) in rbx"},
           {0xa56786, {0xf6, 0x83, 0x1c, 0x01, 0x00, 0x00, 0x01, 0x75, 0x3a, 0xf3, 0x0f, 0x10, 0x8b, 0x18, 0x01, 0x00, 0x00},
            "sprite: only with bit 0 of the flags byte clear it reads the record's float at +0x118"},
           {0xa56797, {0xf3, 0x0f, 0x5e, 0x0d, 0x7d, 0x1e, 0x43, 0x04},
            "sprite: it divides that float by the game constant at 0x4e8861c (0xa5679f + 0x4431e7d)"},
           // Where bit 0 comes from: the battle entity's alive byte, copied on through the record's display nodes.
           {0x801861, {0xc6, 0x83, 0xf9, 0x00, 0x00, 0x00, 0x01},
            "sprite: a new battle entity starts with its alive byte (+0xf9) set"},
           {0x792407, {0xc6, 0x83, 0xf9, 0x00, 0x00, 0x00, 0x00}, "sprite: the death path clears that byte"},
           {0xe4d210, {0xc6, 0x83, 0xf9, 0x00, 0x00, 0x00, 0x00}, "sprite: a second death path clears it too"},
           {0xa8837e, {0x44, 0x8a, 0xb5, 0xf9, 0x00, 0x00, 0x00},
            "sprite: each per-soldier update reads the entity's byte"},
           {0xa887e0, {0x8a, 0x5c, 0x24, 0x17, 0x88, 0x9c, 0x0d, 0x80, 0x00, 0x00, 0x00},
            "sprite: and stores it in the record's newest display node (+0x28; nodes 0x2c apart from +0x58)"},
           {0xac3599, {0x88, 0x47, 0x28}, "sprite: the node read for a draw carries the byte at +0x28"},
           {0xa502df, {0x8a, 0x8c, 0x24, 0xf8, 0x03, 0x00, 0x00, 0x41, 0x8a, 0x85, 0x1c, 0x01, 0x00,
                       0x00, 0x24, 0xfe, 0x08, 0xc8, 0x41, 0x88, 0x85, 0x1c, 0x01, 0x00, 0x00},
            "sprite: every draw copies that byte into bit 0 of the flags byte (+0x11c)"},
           // The soldier identity row (soldier_id.hpp): the display's records and counter, the record's two fields and
           // their two writers, the byte that says how a soldier is drawn, the skinned add's copy of the rows, and the
           // rigid model add's two mesh add calls.
           {0xa5aa8b, {0x48, 0x8d, 0x14, 0xc0, 0x48, 0xc1, 0xe2, 0x05, 0x48, 0x03, 0x97, 0x48, 0x04, 0x00, 0x00},
            "soldier id: a record is the index x 288 from the array at the display's +0x448"},
           {0xa56ba8, {0x44, 0x8b, 0x4d, 0x78}, "soldier id: the submit passes the display's counter (+0x78) on in r9d"},
           {0xa4fde5, {0x41, 0x8b, 0x4d, 0x08, 0x44, 0x39, 0xc9, 0x75, 0x1a, 0x45, 0x84, 0xff, 0x0f, 0x84},
            "soldier id: a pose leaves early when the record's +0x8 is that counter and it is not forced"},
           {0xa4fe4e, {0x45, 0x89, 0x4d, 0x08}, "soldier id: a pose writes the counter to the record's +0x8"},
           {0xa4febd, {0x41, 0x89, 0x85, 0xb8, 0x00, 0x00, 0x00}, "soldier id: and the place's z to +0xb8"},
           {0xa4fecc, {0x49, 0x89, 0x85, 0xb0, 0x00, 0x00, 0x00}, "soldier id: and its x and y to +0xb0"},
           {0xa50553, {0x0c, 0x40}, "soldier id: past its sprite distance a soldier's flags byte gets the card bit"},
           {0xa508ec, {0x41, 0x88, 0x85, 0x1c, 0x01, 0x00, 0x00}, "soldier id: and the pose stores the byte in the record"},
           {0xa56af9, {0x49, 0x89, 0xd5}, "soldier id: the submit keeps the record (rdx) in r13"},
           {0xa56c08, {0x41, 0x8a, 0x8d, 0x1c, 0x01, 0x00, 0x00, 0xf6, 0xc1, 0x02, 0x0f, 0x84, 0x15, 0x01, 0x00, 0x00},
            "soldier id: after its pose the submit reads that byte; with the drawn bit clear it adds nothing"},
           {0xa56c45, {0xf6, 0xc1, 0x40, 0x0f, 0x84, 0x9b, 0x01, 0x00, 0x00},
            "soldier id: with the card bit clear it goes on to the models, past the main views' card"},
           {0xa5a55c, {0xff, 0x45, 0x78}, "soldier id: the display raises its counter at the end of its draw"},
           {0xa75856, {0x43, 0xc7, 0x44, 0x25, 0x08, 0xff, 0xff, 0xff, 0xff},
            "soldier id: a new soldier's record starts never posed (+0x8 = 0xffffffff)"},
           {0x3418887, {0x0f, 0x10, 0x2f, 0x41, 0x0f, 0x11, 0xae, 0x88, 0x00, 0x00, 0x00, 0x0f, 0x10, 0x6f, 0x10,
                        0x41, 0x0f, 0x11, 0xae, 0x98, 0x00, 0x00, 0x00, 0x0f, 0x10, 0x6f, 0x20, 0x41, 0x0f, 0x11, 0xae,
                        0xa8, 0x00, 0x00, 0x00},
            "soldier id: the skinned add copies the 48 bytes of the rows bit for bit into its instance (+0x88, +0x98, "
            "+0xa8)"},
           {0x33f341e, {0x49, 0x8b, 0x06, 0x48, 0x8b, 0x80, 0x18, 0x02, 0x00, 0x00},
            "soldier id: the rigid model add's first mesh call: rax = the mesh class's add (slot 0x218)"},
           {0x33f3442, {0x4c, 0x89, 0xf7, 0x48, 0x8d, 0xb4, 0x24, 0x48, 0x02, 0x00, 0x00, 0x48, 0x8d, 0x94, 0x24, 0x50, 0x02,
                        0x00, 0x00, 0x48, 0x8b, 0x8c, 0x24, 0xf8, 0x00, 0x00, 0x00, 0x4c, 0x8d, 0x84, 0x24, 0xa0, 0x02, 0x00,
                        0x00, 0xff, 0xd0},
            "soldier id: rdi = the mesh, its rows at rsp + 0x250 in rdx, nothing stored between the site and the call"},
           {0x33f3b9a, {0x48, 0x8b, 0x45, 0x00, 0x48, 0x8b, 0x80, 0x18, 0x02, 0x00, 0x00},
            "soldier id: the second mesh call: rax = the mesh class's add (slot 0x218)"},
           {0x33f3bbf, {0x48, 0x89, 0xef, 0x48, 0x8d, 0xb4, 0x24, 0x18, 0x01, 0x00, 0x00, 0x48, 0x8d, 0x94, 0x24, 0x50, 0x02,
                        0x00, 0x00, 0x48, 0x8b, 0x8c, 0x24, 0xf8, 0x00, 0x00, 0x00, 0x4c, 0x8d, 0x84, 0x24, 0x20, 0x01, 0x00,
                        0x00, 0xff, 0xd0},
            "soldier id: rdi = the mesh, its rows at rsp + 0x250 in rdx, nothing stored between the site and the call"},
           // A soldier's rigid parts are added on its submit's thread: the submit calls its model's add (slot 0xc8),
           // whose part adds call the rigid model add (slot 0xf8) directly.
           {0xa58449, {0xff, 0x90, 0xc8, 0x00, 0x00, 0x00}, "soldier id: the submit calls its model's add (slot 0xc8)"},
           {0x33e60e5, {0xeb, 0x19}, "soldier id: the model's add goes on into the instance's add (0x33e6100)"},
           {0x33e6695, {0x48, 0x8b, 0x07, 0x48, 0x8b, 0x80, 0xf8, 0x00, 0x00, 0x00},
            "soldier id: the instance's add loads the rigid model add (slot 0xf8)"},
           {0x33e66cd, {0xff, 0xd0}, "soldier id: and calls it"},
           {0x33ed111, {0x48, 0x8b, 0x07, 0x48, 0x8b, 0x80, 0xf8, 0x00, 0x00, 0x00},
            "soldier id: an attached part's add loads it (slot 0xf8)"},
           {0x33ed135, {0xff, 0xd0}, "soldier id: and calls it"},
           // The parallel effects row: the bytes the loader checks before it hooks its five guards, and each
           // instruction of the walk and of the per-type update whose number sites.h holds.
           {0x34e0130, {0x8b, 0x47, 0x14, 0x85, 0xc0}, "effects: the pool take's first bytes"},
           {0x34e0170, {0x8b, 0x46, 0x04, 0x85, 0xc0}, "effects: the pool's list take's first bytes"},
           {0x34e01a0, {0x53, 0x48, 0x83, 0xec, 0x10}, "effects: the pool return's first bytes"},
           {0x32ffa60, {0x48, 0x8b, 0xbf, 0x28, 0x02, 0x00, 0x00, 0x48, 0x8b, 0x07, 0x48, 0x8b, 0x40, 0x40, 0xff, 0xe0},
            "effects: the spawn thunk"},
           {0x35314b0, {0x41, 0x57, 0x41, 0x56, 0x53, 0x49, 0x89, 0xfe, 0x41, 0x8b, 0x5e, 0x30, 0x41, 0x3b, 0x5e, 0x34, 0x74, 0x3c},
            "effects: the piece body's first bytes"},
           {0x32fc384, {0x49, 0x8b, 0x84, 0x24}, "effect walk: mov rax, [r12 + the table's slots]"},
           {0x32fc38c, {0x41, 0x8b, 0x8c, 0x24}, "effect walk: mov ecx, [r12 + the table's capacity]"},
           {0x32fc394, {0x48, 0x8d, 0x0c, 0x49, 0x48, 0x8d, 0x0c, 0xc8}, "effect walk: the end is slots + capacity x 24"},
           {0x32fc2f6, {0x49, 0x8d, 0x84, 0x24}, "effect walk: lea rax, [r12 + the empty key]"},
           {0x32fc303, {0x49, 0x8d, 0x84, 0x24}, "effect walk: lea rax, [r12 + the deleted key]"},
           {0x32fc32c, {0x48, 0x8b, 0x7e}, "effect walk: mov rdi, [rsi + the slot's value]"},
           {0x32fc330, {0x48, 0x85, 0xff}, "effect walk: a null value is skipped"},
           {0x32fc354, {0x48, 0x83, 0xc6}, "effect walk: add rsi, a slot's bytes"},
           {0x32fc36a, {0xe8}, "effect walk: the first key compare is a direct call"},
           {0x32fc37b, {0xe8}, "effect walk: the second key compare is a direct call"},
           {0x34ad19e, {0x49, 0x89, 0xfe}, "effect type update: r14 is the type"},
           {0x34ad1c6, {0x41, 0x8b, 0x5e}, "effect type update: mov ebx, [r14 + the instance count]"},
           // The walk's second way in: a two-byte jump to it, 16 bytes before (the hook comment's note).
           {0x32fbf50, {0xeb, 0x0e}, "effect walk: the jump to the walk before it"},
           // The key compare: lengths (a uint32_t at 0) first, then the bytes at +8; it only reads and returns in al.
           {0x50def0, {0x44, 0x8b, 0x07, 0x44, 0x3b, 0x06, 0x75, 0x2a, 0x45, 0x85, 0xc0, 0xb0, 0x01, 0x74, 0x22, 0x48, 0x8b,
                       0x57, 0x08, 0x48, 0x8b, 0x76, 0x08},
            "effect walk: the key compare reads two counted strings"},
       }) {
    Expect(std::equal(fact.bytes.begin(), fact.bytes.end(), at(fact.address)), fact.what);
  }
  // The row's own numbers (soldier_id.hpp) are the ones in that code: a wrong one would leave every card without its key.
  Expect(word_at(0xa56c08 + 3) == soldier_id::RECORD_FLAGS && word_at(0xa508ec + 3) == soldier_id::RECORD_FLAGS
             && (*at(0xa56c0f + 2) | *at(0xa56c45 + 2)) == soldier_id::RECORD_DRAWN_AS_CARD
             && word_at(0xa56d06 + 3) == soldier_id::RECORD_PLACE,
         "soldier id: the byte and the two bits the row asks are the submit's own, the card stands at the record's place");
  // addss xmm0, [rip + disp32] at 0xa50494: the random value comes to the site less 0.5.
  Expect(word_at(0xa5049c + static_cast<int32_t>(word_at(0xa50498))) == 0xbf000000, "sprite: the constant before the site is -0.5");
  Expect(std::memcmp(at(GET_SCENE_CAMERA), GET_SCENE_CAMERA_CODE.data(), GET_SCENE_CAMERA_CODE.size()) == 0
             && std::memcmp(at(GET_CAMERA_POSITION), GET_CAMERA_POSITION_CODE.data(), GET_CAMERA_POSITION_CODE.size()) == 0,
         "grass draw: the two camera getters hold the code the hook expects");
  {
    // The hash init takes: over [entry, the instruction after the no-LOD jump), with the hook's site in it. One byte
    // of it changed is another hash.
    uint8_t* draw = at(SITES[LABEL_GRASS_DRAW_ENTRY].address);
    Expect(battle_step::Fnv1a<uint32_t>(draw, GRASS_DRAW_NO_LOD_BYTES) == GRASS_DRAW_NO_LOD_HASH && draw[GRASS_DRAW_NO_LOD_BYTES - 5] == 0xe9,
           "grass draw: its code up to the no-LOD return is the code that was read");
    draw[0x80] ^= 1;
    Expect(battle_step::Fnv1a<uint32_t>(draw, GRASS_DRAW_NO_LOD_BYTES) != GRASS_DRAW_NO_LOD_HASH, "grass draw: a patched byte is found");
    draw[0x80] ^= 1;
  }

  // Each engine value in the game's own code: its static constructor call passes the object, the name and a plain
  // default stored just before (mov byte / dword [rsp + n], imm). The objects are only built when the game runs.
  for (const TweakKind& kind : TWEAK_KINDS) {
    // mov qword [register], imm32: REX.W (with or without B), c7, a register-indirect operand, the table.
    bool stores_table = false;
    for (uintptr_t address = kind.constructor; address < kind.constructor + 0x100; ++address) {
      const uint8_t operand = *at(address + 2);
      stores_table = stores_table
                     || ((*at(address) == 0x48 || *at(address) == 0x49) && *at(address + 1) == 0xc7
                         && (operand & 0xf8) == 0 && (operand & 7) != 4 && (operand & 7) != 5
                         && word_at(address + 3) == kind.table);
    }
    Expect(stores_table, "tweaks: each type's constructor stores its table");
  }
  size_t tweaks_in_code = 0;
  for (const TweakEntry& entry : TWEAKS) {
    if (entry.object == 0) continue;
    const TweakKind& kind = TWEAK_KINDS[entry.type];
    bool ok = entry.object >= image.writable_lo && entry.object + kind.value_offset + kind.value_bytes <= image.writable_hi;
    ok = ok && *at(entry.constructor_call) == 0xe8
         && entry.constructor_call + 5 + word_at(entry.constructor_call + 1) == kind.constructor;
    ok = ok && entry.default_store < entry.constructor_call && entry.constructor_call - entry.default_store < 0x80;
    // c6 (byte) or c7 (dword), [rsp], [rsp + disp8] or [rsp + disp32], then the immediate.
    const uint8_t mode = *at(entry.default_store + 1);
    const uintptr_t immediate = entry.default_store + 3 + ((mode == 0x44) ? 1 : ((mode == 0x84) ? 4 : 0));
    ok = ok && *at(entry.default_store) == ((kind.value_bytes == 1) ? 0xc6 : 0xc7)
         && (mode == 0x04 || mode == 0x44 || mode == 0x84) && *at(entry.default_store + 2) == 0x24;
    uint32_t stored = 0;
    std::memcpy(&stored, at(immediate), kind.value_bytes);
    ok = ok && stored == entry.default_bits;
    bool passes_object = false;
    bool passes_name = false;
    for (uintptr_t address = entry.default_store; ok && address < entry.constructor_call; ++address) {
      passes_object = passes_object || (*at(address) == 0xbf && word_at(address + 1) == entry.object);  // mov edi
      if (*at(address) != 0xbe) continue;  // mov esi
      const uintptr_t text = word_at(address + 1);
      passes_name = passes_name
                    || (text >= GAME_LO && text + TWEAK_NAME_CAPACITY <= image.end
                        && std::strcmp(reinterpret_cast<const char*>(text), entry.name) == 0);
    }
    if (ok && passes_object && passes_name) {
      ++tweaks_in_code;
    } else {
      std::printf("  tweak %s: not as tweaks.h says\n", entry.name);
    }
  }
  std::printf("  tweaks: %zu constructor calls match\n", tweaks_in_code);
  Expect(tweaks_in_code == TWEAKS.size() - 2, "tweaks: every object's constructor call passes its name and default");

  // The parallel effects row's numbers in the game's own code (sites.h's effect block).
  Expect(std::memcmp(at(EFFECT_FLAG_READ_ADDRESS), EFFECT_FLAG_READ.data(), EFFECT_FLAG_READ.size()) == 0
             && EFFECT_FLAG_READ_ADDRESS + EFFECT_FLAG_READ.size() + word_at(EFFECT_FLAG_READ_ADDRESS + 2) == EFFECT_FLAG
             && EFFECT_FLAG == TWEAKS[tweaks::LOADER_FLAG_TWEAK].object + TWEAK_KINDS[TWEAK_BOOL].value_offset,
         "effects: the game's read of the flag is the code that was read, and the flag is the value of the tweak the loader "
         "writes");
  Expect(word_at(0x32fc384 + 4) == EFFECT_TABLE_SLOTS && word_at(0x32fc38c + 4) == EFFECT_TABLE_CAPACITY
             && word_at(0x32fc2f6 + 4) == EFFECT_EMPTY_KEY && word_at(0x32fc303 + 4) == EFFECT_DELETED_KEY
             && *at(0x32fc32c + 3) == EFFECT_SLOT_VALUE && *at(0x32fc354 + 3) == EFFECT_SLOT_BYTES && EFFECT_SLOT_BYTES == 24
             && *at(0x34ad1c6 + 3) == EFFECT_TYPE_COUNT,
         "effect walk: each offset of sites.h is the operand of the walk's own instruction");
  Expect(0x32fc36a + 5 + word_at(0x32fc36a + 1) == EFFECT_KEY_EQUAL && 0x32fc37b + 5 + word_at(0x32fc37b + 1) == EFFECT_KEY_EQUAL,
         "effect walk: both key compares call the function sites.h names");
  Expect(*at(0x354ca1a + 3) == TASK_RANGE_FIRST && *at(0x354ca1e + 3) == TASK_RANGE_END
             && *at(0x354ca5a + 3) == TASK_RANGE_END && *at(0x354ca24 + 3) == TASK_BODY
             && *at(0x354ca33 + 3) == BODY_LIST && *at(0x354ca39 + 3) == LIST_ITEMS
             && word_at(0x354ca28 + 2) < SOLDIER_INSTANCE_BYTES,
         "list warm: each offset of hooks.hpp is the operand of the write task's own instruction");
  // The particle sum row's facts (hooks.hpp ParticleSum's note), read from the game's file. Its three sites' own
  // bytes are the windows the site checks compare with the file.
  {
    static_assert(SITES[LABEL_PARTICLE_PASS].address == 0x3108cd0 && SITES[LABEL_PARTICLE_EPOCH].address == 0x32fc4f0
                  && SITES[LABEL_PARTICLE_SUM].address == 0x32fba50);
    // push rbp; push r15; push r14: three whole instructions at each site.
    static constexpr std::array<uint8_t, 5> PUSHES = {0x55, 0x41, 0x57, 0x41, 0x56};
    static_assert(std::ranges::all_of(std::array{LABEL_PARTICLE_PASS, LABEL_PARTICLE_EPOCH, LABEL_PARTICLE_SUM}, [](SiteLabel label) {
      const Site& site = SITES[label];
      return site.kind == SITE_HOOK && site.length == PUSHES.size() && site.group == LABEL_PARTICLE_PASS
             && std::equal(PUSHES.begin(), PUSHES.end(), site.window.begin() + SITE_MARGIN);
    }));
    const auto calls = [&](uintptr_t address, uintptr_t target) {
      return *at(address) == 0xe8 && address + 5 + static_cast<int32_t>(word_at(address + 1)) == target;
    };
    Expect(calls(0x32fd01c, SITES[LABEL_PARTICLE_SUM].address),
           "particle sum: the node's draw into a view calls the sum (its one live caller)");
    // What particle_ahead.hpp takes from the game's code: the sum's count per type, the scene the pass reads
    // (mov rdi, [rbx + 0x10], its first argument in rbx) and that scene's node list, as the loop right before the pass
    // walks it (cmp ebp, [rbx + 0x724]; mov rcx, [rbx + 0x728]), and the types' list and the emitters' table slot.
    Expect(calls(0x32fbade, particle_ahead::TYPE_COUNT) && *at(0x3108ceb + 2) == 0xfb
               && *at(0x3108d51 + 3) == particle_ahead::RENDER_SCENE
               && word_at(0x30b6268 + 2) == particle_ahead::SCENE_NODE_COUNT
               && word_at(0x30b6252 + 3) == particle_ahead::SCENE_NODES && *at(0x34ace2e + 3) == EFFECT_TYPE_COUNT,
           "particles ahead: the count per type is the sum's own, and the live scene's list is where the hand-out reads it");
    // What early_sort.hpp takes from it: the byte the scene's update tests (cmp byte [rbx + 0x2958], 0), the pass's test
    // of the node count, the soldier list's start in the node's update (cmp byte [rbx + flag], 0; mov byte [rbx + flag],
    // 1; mov rdi, [rbx + task]; xor esi, esi; the start), and the virtual that tells a mesh's kind in the sort.
    Expect(word_at(0x30b5eb4 + 2) == early_sort::SCENE_REGISTER_AGAIN
               && word_at(0x30b6238 + 2) == early_sort::SCENE_NODE_COUNT && word_at(0x30b6252 + 3) == early_sort::SCENE_NODES
               && word_at(0x33f5b36 + 2) == early_sort::SOLDIER_LIST.flag && *at(0x33f5b36 + 6) == 0
               && word_at(0x33f5b3f + 2) == early_sort::SOLDIER_LIST.flag && *at(0x33f5b3f + 6) == 1
               && word_at(0x33f5b46 + 3) == early_sort::SOLDIER_LIST.group && *at(0x33f5b4d) == 0x31
               && *at(0x33f5b4d + 1) == 0xf6 && calls(0x33f5b4f, early_sort::TASK_START)
               && word_at(0x354fe5f + 2) == early_sort::MESH_PREPARE_SLOT * sizeof(void*),
           "early soldier sort: the scene's fields and the soldier list's start are where the header has them");
    for (const Site& site : {early_sort::UPDATE_SITE, early_sort::FREE_SITE}) {
      Expect(std::memcmp(at(site.address - SITE_MARGIN), site.window.data(), site.length + (2 * SITE_MARGIN)) == 0,
             "early soldier sort: a site's window is the file's");
    }
    for (const Site& site : {ground_tiles::PLAIN_SITE, ground_tiles::CUSTOM_SITE}) {
      Expect(std::memcmp(at(site.address - SITE_MARGIN), site.window.data(), site.length + (2 * SITE_MARGIN)) == 0,
             "ground tiles: a site's window is the file's");
    }
    for (const battle_step::CodeRange& range : ground_tiles::CODE_RANGES) {
      Expect(battle_step::Fnv1a<uint64_t>(at(range.address), range.length) == range.hash, "ground tiles: the code is the file's");
    }
    // The one call of the custom tiles' function, and one of the plain tiles'.
    Expect(calls(0x32ecbbe, ground_tiles::CUSTOM), "ground tiles: the custom draw's caller");
    Expect(calls(0x32ec45c, ground_tiles::PLAIN), "ground tiles: a caller of the plain draw");
    const Site& scene_views = pack_window::SCENE_VIEWS_SITE;
    Expect(std::memcmp(at(scene_views.address - SITE_MARGIN), scene_views.window.data(),
                       scene_views.length + (2 * SITE_MARGIN)) == 0
               && battle_step::Fnv1a<uint64_t>(at(pack_window::SCENE_VIEWS_CODE[0].address), pack_window::SCENE_VIEWS_CODE[0].length)
                      == pack_window::SCENE_VIEWS_CODE[0].hash
               && calls(0x30b169d, scene_views.address) && calls(0x30b0e1f, scene_views.address),
           "picking lists: the site's window, the code behind it and its two callers are the file's");
    // lea rax, [r14 + r9 + 0x7c8]: a pass kind's word, 32 bytes a kind.
    Expect(word_at(0x30b2ae4 + 4) + (0x20 * 0x5f) == pack_window::SCENE_PICKING_MASK,
           "picking lists: the word is pass kind 0x5f's");
    // cmp byte [rip + disp32], 0 at 0x32fba64, the sum's first test.
    Expect(*at(0x32fba64) == 0x80 && *at(0x32fba65) == 0x3d && *at(0x32fba6a) == 0
               && 0x32fba6b + static_cast<int32_t>(word_at(0x32fba66)) == PARTICLE_DEBUG_FLAG,
           "particle sum: the sum's first test reads the debug byte the hook passes on");
    constexpr std::array<uint8_t, 3> UPDATE_SLOT_CALL = {0xff, 0x50, 0x70};  // call [rax + 0x70]
    Expect(calls(0x31055c4, 0x30b6170) && calls(0x30b61f9, 0x30b5e20)
               && std::equal(UPDATE_SLOT_CALL.begin(), UPDATE_SLOT_CALL.end(), at(0x30b5f36))
               && calls(0x31055d9, SITES[LABEL_PARTICLE_PASS].address) && 0x31055d9 + 5 == FRAME_PASS_RETURN,
           "particle sum: the frame's render updates every node through slot +0x70, then calls the view pass; "
           "FRAME_PASS_RETURN is behind that call");
    uint64_t update_slot = 0;
    std::memcpy(&update_slot, at(0x3c3ce40), sizeof(update_slot));
    Expect(update_slot == SITES[LABEL_PARTICLE_EPOCH].address,
           "particle sum: the effects node's slot +0x70 holds the node update, the epoch's site");
  }
  // The unit copy row: each offset is the operand of the game's own instruction in the soldier or the rigid write
  // task; both executes hash as hooks.hpp says, and one changed byte of each copy call is found; the tests' copies of
  // the two executes (fake_loader.hpp) are the game's bytes.
  Expect(*at(0x354cfe7 + 2) == TASK_RANGE_FIRST && *at(0x354cfea + 3) == TASK_RANGE_END && *at(0x354cff3 + 3) == TASK_BODY
             && *at(0x354ca30 + 2) == 0x03 && *at(0x354cff7 + 2) == 0x1e && BODY_TARGET == 0
             && word_at(0x354cffa + 3) == TARGET_RIGID_RECORDS && word_at(0x354d035 + 3) == TARGET_RIGID_RECORDS
             && *at(0x354d005 + 3) == TARGET_RING_MEMORY && *at(0x354d040 + 3) == TARGET_RING_MEMORY
             && *at(0x354ca4f + 3) == TARGET_RING_MEMORY && *at(0x354d009 + 2) == TARGET_RECORD_BYTES
             && *at(0x354d044 + 2) == TARGET_RECORD_BYTES && *at(0x354ca44 + 2) == TARGET_RECORD_BYTES
             && *at(0x354ca49 + 2) == BODY_FIRST_RING_INDEX && word_at(0x354ca28 + 2) == SOLDIER_RECORD_OFFSET
             && SOLDIER_RECORD_OFFSET + UNIT_RECORD_SIZES.front() <= SOLDIER_INSTANCE_BYTES,
         "unit copy: each offset of hooks.hpp is the operand of a write task's own instruction");
  // The soldier runs row's code check (soldier_runs.hpp CheckGameCode) on the game's bytes: it holds as they are; one
  // changed byte in any range, at the first and at the last place, is found; the loop tops take a jump to a prefetch with
  // PerfFix there alone; the loader's four places are the game's or nops, two and two.
  {
    LoaderApi quiet = {};
    quiet.log = CountSoldierRunsLines;
    bool merges = true;
    const auto holds = [&](bool perffix) {
      const uint32_t lines_before = soldier_runs_differs_lines;
      const bool result = soldier_runs::CheckGameCode(perffix, &merges, quiet);
      return result && soldier_runs_differs_lines == lines_before;
    };
    const auto refused = [&](bool perffix) {
      const uint32_t lines_before = soldier_runs_differs_lines;
      const bool result = soldier_runs::CheckGameCode(perffix, &merges, quiet);
      return !result && soldier_runs_differs_lines == lines_before + 1;
    };
    bool found = holds(false) && !merges && holds(true) && !merges;
    Expect(found, "soldier runs: the row's code check holds on the game file, shader sets apart");
    uint64_t looked_at = 0;
    for (const battle_step::CodeRange& range : soldier_runs::CODE_RANGES) {
      for (const uintptr_t place : {uintptr_t{range.address}, uintptr_t{range.address} + (range.length / 2),
                                    uintptr_t{range.address} + range.length - 1}) {
        *at(place) ^= 1;
        found = found && refused(true);
        *at(place) ^= 1;
      }
      looked_at += range.length;
    }
    // Together with the loops' first five bytes and the places below they are both loops and the submit function whole.
    for (const auto& loop : soldier_runs::SET_PLACES) {
      looked_at += loop[0].length + loop[1].length;
    }
    for (const soldier_runs::CodePlace& top : soldier_runs::LOOP_TOPS) {
      looked_at += top.length;
    }
    Expect(found && looked_at + (2 * 5) == 0x9af + 0x3b5 + 0x298 + 0x50e,
           "soldier runs: a changed byte at either end or in the middle of any code range is found, with one line, and "
           "the ranges and places leave no byte of the four functions out");
    found = true;
    // The code the jump goes to: (a load) prefetcht0 [rdi], the top's own bytes, the jump back behind them.
    auto* const page = static_cast<uint8_t*>(api.code_near_game(0x200));
    const auto jump_to = [](uint8_t* from, uintptr_t target) {
      from[0] = 0xe9;
      const auto displacement = static_cast<int32_t>(target - (reinterpret_cast<uintptr_t>(from) + 5));
      std::memcpy(from + 1, &displacement, sizeof(displacement));
    };
    const auto refused_jump = [&] {
      const uint32_t lines_before = soldier_runs_jump_lines;
      return !soldier_runs::CheckGameCode(true, &merges, quiet) && soldier_runs_jump_lines == lines_before + 1;
    };
    for (const soldier_runs::CodePlace& top : soldier_runs::LOOP_TOPS) {
      const uintptr_t behind = uintptr_t{top.address} + top.length;
      const auto write_code = [&](size_t before, uint8_t opcode, uintptr_t back) {
        std::memset(page, 0x90, 0x200);
        page[0] = 0x0f;
        page[1] = opcode;
        page[2] = 0x0f;
        std::memcpy(page + before, top.bytes.data(), top.length);
        jump_to(page + before + top.length, back);
      };
      write_code(29, 0x18, behind);
      jump_to(at(top.address), reinterpret_cast<uintptr_t>(page));
      found = found && refused(false) && holds(true);
      write_code(3, 0x18, behind);
      found = found && holds(true);
      write_code(63, 0x18, behind);
      found = found && holds(true);
      write_code(64, 0x18, behind);  // too much code in front
      found = found && refused_jump();
      write_code(29, 0x1f, behind);  // no prefetch
      found = found && refused_jump();
      write_code(29, 0x18, behind + 1);  // back to another place
      found = found && refused_jump();
      write_code(29, 0x18, behind);
      page[29 + top.length] = 0xe8;  // no jump back
      found = found && refused_jump();
      write_code(29, 0x18, behind);
      page[29 + top.length - 1] ^= 1;  // the game's bytes changed
      found = found && refused_jump();
      // The other order: the top's own bytes at the start, prefetcht0 [rdi] at `prefetch`, the jump back at `back_at`.
      const auto write_bytes_first = [&](size_t prefetch, uint8_t opcode, size_t back_at, uintptr_t back) {
        std::memset(page, 0x90, 0x200);
        std::memcpy(page, top.bytes.data(), top.length);
        page[prefetch] = 0x0f;
        page[prefetch + 1] = opcode;
        page[prefetch + 2] = 0x0f;
        jump_to(page + back_at, back);
      };
      bool other_order = true;
      write_bytes_first(top.length, 0x18, top.length + 3u, behind);
      other_order = other_order && refused(false) && holds(true);
      write_bytes_first(top.length + 25u, 0x18, top.length + 28u, behind);
      other_order = other_order && holds(true);
      write_bytes_first(top.length + 25u, 0x18, top.length + 63u, behind);
      other_order = other_order && holds(true);
      write_bytes_first(top.length + 25u, 0x18, top.length + 64u, behind);  // too much code behind
      other_order = other_order && refused_jump();
      write_bytes_first(top.length + 25u, 0x1f, top.length + 28u, behind);  // no prefetch
      other_order = other_order && refused_jump();
      write_bytes_first(top.length + 25u, 0x18, top.length + 28u, behind + 1);  // back to another place
      other_order = other_order && refused_jump();
      write_bytes_first(top.length + 25u, 0x18, top.length + 28u, uintptr_t{top.address});  // runs the bytes twice
      other_order = other_order && refused_jump();
      write_bytes_first(top.length + 25u, 0x18, top.length + 28u, behind);
      page[top.length + 28u] = 0xe8;  // no jump back
      other_order = other_order && refused_jump();
      write_bytes_first(top.length + 25u, 0x18, top.length + 28u, behind);
      page[top.length - 1] ^= 1;  // the game's bytes changed
      other_order = other_order && refused_jump();
      write_bytes_first(top.length + 25u, 0x18, top.length + 28u, behind);
      std::memmove(page + 1, page, 0x100);  // something in front of the bytes
      page[0] = 0x90;
      jump_to(page + top.length + 29u, behind);
      other_order = other_order && refused_jump();
      write_bytes_first(top.length + 25u, 0x18, top.length + 28u, behind);
      jump_to(page + top.length, behind);  // the prefetch behind the jump back never runs
      other_order = other_order && refused_jump();
      Expect(other_order, "soldier runs: the top's own bytes first and a prefetch behind them are taken too, by the same rules");
      // Memory that does not run, and none at all.
      write_code(29, 0x18, behind);
      DWORD before = 0;
      auto* const other = VirtualAlloc(reinterpret_cast<void*>(uintptr_t{0x61000000}), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
      found = found && other != nullptr;
      if (other != nullptr) {
        jump_to(at(top.address), reinterpret_cast<uintptr_t>(other));
        std::memcpy(other, page, 29);
        std::memcpy(static_cast<uint8_t*>(other) + 29, top.bytes.data(), top.length);
        jump_to(static_cast<uint8_t*>(other) + 29 + top.length, behind);
        found = found && refused_jump();
        VirtualProtect(other, 0x1000, PAGE_EXECUTE_READ, &before);
        found = found && holds(true);  // the same code where it runs
        VirtualFree(other, 0, MEM_RELEASE);
        found = found && refused_jump();
      }
      *at(top.address) = 0xe8;
      found = found && refused(true);
      std::memcpy(at(top.address), top.bytes.data(), top.length);
      found = found && holds(false);
    }
    Expect(found, "soldier runs: a jump at a loop's top is taken with PerfFix's module loaded and refused without it; it must "
                  "go to a prefetch, the top's own bytes and the way back behind them; a call there is refused");
    found = true;
    const auto set_places = [&](uint32_t nops) {
      for (uint32_t bit = 0; bit < 4; ++bit) {
        const soldier_runs::CodePlace& place = soldier_runs::SET_PLACES[bit / 2][bit % 2];
        std::memcpy(at(place.address), place.bytes.data(), place.length);
        if ((nops & (1u << bit)) != 0) {
          std::memset(at(place.address), 0x90, place.length);
        }
      }
    };
    for (uint32_t nops = 0; nops < 16; ++nops) {
      set_places(nops);
      const bool colour_whole = (nops & 3) == 0 || (nops & 3) == 3;
      const bool depth_whole = (nops >> 2) == 0 || (nops >> 2) == 3;
      found = found && ((colour_whole && depth_whole) ? (holds(false) && merges == (nops == 15)) : refused(false));
    }
    set_places(0);
    *at(soldier_runs::SET_PLACES[0][1].address + 3) ^= 1;
    found = found && refused(false);
    set_places(0);
    Expect(found && holds(false), "soldier runs: the loader's places are the game's or nops, two and two; sets merge only "
                                  "with all four nops, and one of a loop's two alone is refused");
  }
  {
    const auto hashes_hold = [&] {
      return std::ranges::all_of(UNIT_COPY_CODE_RANGES, [&](const battle_step::CodeRange& range) {
        return battle_step::Fnv1a<uint64_t>(at(range.address), range.length) == range.hash;
      });
    };
    bool changes_found = hashes_hold();
    for (const uintptr_t copy_call : {uintptr_t{0x354ca53}, uintptr_t{0x354d014}, uintptr_t{0x354d04f}}) {
      changes_found = changes_found && *at(copy_call) == 0xe8
                      && static_cast<uint32_t>(copy_call + 5 + word_at(copy_call + 1)) == 0x409c60;
      *at(copy_call + 4) ^= 1;
      changes_found = changes_found && !hashes_hold();
      *at(copy_call + 4) ^= 1;
    }
    // The ranges end with each execute's ret, and the byte behind each is outside (padding).
    for (const battle_step::CodeRange& range : UNIT_COPY_CODE_RANGES) {
      changes_found = changes_found && *at(range.address + range.length - 1) == 0xc3;
      *at(range.address + range.length) ^= 1;
      changes_found = changes_found && hashes_hold();
      *at(range.address + range.length) ^= 1;
    }
    Expect(changes_found && hashes_hold(),
           "unit copy: both write tasks' executes hash as read, each of the three copy calls is a call of the game's "
           "one memcpy import, and a changed byte of any is found");
    Expect(std::memcmp(at(UNIT_COPY_CODE_RANGES[0].address), SOLDIER_WRITE_CODE.data(), SOLDIER_WRITE_CODE.size()) == 0
               && UNIT_COPY_CODE_RANGES[0].length == SOLDIER_WRITE_CODE.size()
               && std::memcmp(at(UNIT_COPY_CODE_RANGES[1].address), RIGID_WRITE_CODE.data(), RIGID_WRITE_CODE.size()) == 0
               && UNIT_COPY_CODE_RANGES[1].length == RIGID_WRITE_CODE.size(),
           "unit copy: the tests' copies of both executes are the game file's bytes");
  }

  WriteTweakObjects();
  // Every row in: what one game run takes of the loader's page fits what is left of it in a real start. Measured
  // (12-11, loader 1.3.56 with attila_8p64 1.6.14 and its shadow refresh 2): 0x1390 bytes are taken before this
  // plugin's init, so 0xc70 are ours at most (the figure read from loader 1.3.28's source, 0x10c0 with every hook of
  // its own on, left out the other plugin and was too low). The plugin takes its hooks' blocks from the page and
  // nothing else: its own blocks lie in its own region (main.cpp OwnCodeNearGame). With them in the page (the test
  // key OwnNearCodeArm 0, the plugin before 12-11) this run took 0xe8b bytes and did not fit.
  constexpr size_t LOADER_OWN_NEAR_CODE_BYTES = 0x1390;
  WriteLoaderGuards();
  const size_t near_code_before = near_code_used;
  // The battle step row reads the game's own code here: as it expects, with no line. The contact split row too, at
  // init and again at the game's start, with every site of ours in; its bit is in the build's default, so its lane
  // waits for the first tick. The hand-over row the same (hand_over.hpp CODE_RANGES and TABLE_WORDS on the game's own
  // code); its first point's bit is in the default too (ATN 12-15), so its lane waits as well.
  constexpr uint32_t HAND_OVER_WAITS = uint32_t{ENGINE_NOT_USED_YET} << ENGINE_HAND_OVER_SHIFT;
  constexpr uint32_t HAND_OVER_DIFFERS = uint32_t{ENGINE_CODE_DIFFERS} << ENGINE_HAND_OVER_SHIFT;
  // The fatigue memo is on by default, and its init step probes the game's lookup through the loader's original. The
  // lookup is a leaf: its entry, then its body (the memo's first held code), which ends with its one ret. Its page
  // (VirtualProtect is page-granular; no other site of the plugin lies in it) stays executable from this init on, the
  // copies' inits below included.
  constexpr uint32_t LOOKUP = fatigue_memo::ENTRY_SITES[fatigue_memo::ENTRY_LOOKUP].address;
  static_assert(fatigue_memo::HELD_CODE[0].lo == LOOKUP + fatigue_memo::ENTRY_BYTES);
  Expect(*at(fatigue_memo::HELD_CODE[0].hi - 1) == 0xc3, "fatigue memo: the lookup's held code ends with its ret");
  DWORD lookup_protection = 0;
  Expect(VirtualProtect(at(LOOKUP), fatigue_memo::HELD_CODE[0].hi - LOOKUP, PAGE_EXECUTE_READWRITE, &lookup_protection)
             != FALSE,
         "fatigue memo: the game's lookup executable for the init's probe");
  // The pose multiply's init step runs the game's function too (pose_multiply.hpp Install), on its own page.
  Expect(VirtualProtect(at(pose_multiply::FUNCTION), pose_multiply::FUNCTION_BYTES, PAGE_EXECUTE_READWRITE,
                        &lookup_protection) != FALSE,
         "pose multiply: the game's function executable for the init's check");
  const Plugin plugin =
      ExpectPluginDll(api, argv[1], false, ENGINE_NOT_USED_YET, ENGINE_NOT_USED_YET, ENGINE_NOT_USED_YET);
  Expect(Logged("renodx_attila64: fatigue memo: on (0x1e79490, 0x265bad0; block ") && !Logged("fatigue memo: off"),
         "fatigue memo: on in the default start (its probe of the game's lookup passed)");
  Expect(Logged("renodx_attila64: pose multiply: in (call "), "pose multiply: in in the default start");
  // The square root sites as a start left them: how many hold game_code.hpp's bytes (`ours`), or the game's own call
  // or jmp to the import's PLT entry, through which the game calls the loader's function.
  constexpr size_t SQRT_SITE_COUNT = SQRT_CALLS.size() + SQRT_TAIL_JUMPS.size();
  const auto sqrt_sites_holding = [&](bool ours) {
    size_t count = 0;
    for (const auto& [sites, opcode, written] :
         {std::tuple{std::span<const uint32_t>(SQRT_CALLS), uint8_t{0xe8}, game_code::SQRT_CALL_BYTES},
          std::tuple{std::span<const uint32_t>(SQRT_TAIL_JUMPS), uint8_t{0xe9}, game_code::SQRT_TAIL_BYTES}}) {
      for (const uint32_t address : sites) {
        const bool holds_ours = std::memcmp(at(address), written.data(), written.size()) == 0;
        // The rel32 from the site's end, in the game's 32-bit address arithmetic (it wraps below the site).
        const uint32_t target = address + static_cast<uint32_t>(written.size()) + word_at(address + 1);
        const bool holds_games = *at(address) == opcode && target == SQRT_PLT;
        count += ((ours ? holds_ours : holds_games) ? 1 : 0);
      }
    }
    return count;
  };
  char sqrt_line[128];
  std::snprintf(sqrt_line, sizeof(sqrt_line), "renodx_attila64: game code: sqrt sites %zu of %zu written in ",
                SQRT_SITE_COUNT, SQRT_SITE_COUNT);
  Expect(Logged(sqrt_line) && sqrt_sites_holding(true) == SQRT_SITE_COUNT,
         "sqrt: the default start (SqrtInPlace on without a key) writes every site with game_code.hpp's bytes");
  Expect(!Logged("battle step: "), "battle step: init finds the code that was read");
  Expect(!Logged("contact split: ") && plugin.block != nullptr
             && plugin.block->engine_status.load()
                    == ((uint32_t{ENGINE_NOT_USED_YET} << ENGINE_STEP_SHIFT) | (uint32_t{ENGINE_NOT_USED_YET} << ENGINE_SPLIT_SHIFT)
                        | HAND_OVER_WAITS),
         "contact split: init and the game's start find the code that was read");
  // The two list append entries lie in functions the contact split reads: each written entry (a jmp through its
  // form's slot, six bytes that hold this run's slot address) passes that check as ours, at init and at the game's
  // start, only with its written bytes' value stored in its mask's place.
  Expect(Logged("renodx_attila64: site PB_ENTRY_6B7F50 0x6b7f50: applied")
             && Logged("renodx_attila64: site PB_ENTRY_6877B0 0x6877b0: applied") && *at(0x6b7f50) == 0xff
             && *at(0x6b7f51) == 0x25 && *at(0x6877b0) == 0xff && *at(0x6877b1) == 0x25
             && !Logged("PB_ENTRY_6B7F50 changed") && !Logged("PB_ENTRY_6877B0 changed"),
         "list append entries: both written as a jmp through a slot in the default start, and the contact split's "
         "check holds with them");
  Expect(!Logged("hand-over: game code differs") && Logged("renodx_attila64: site HANDOVER_POINT_1 0x574c7f: applied")
             && Logged("renodx_attila64: site HANDOVER_POINT_2 0x574c8c: applied"),
         "hand-over: init and the game's start find the code that was read, both points' stubs are in on the game's "
         "bytes");
  // The loader's block for each hook of the rows in by default, or of the rows off by default (ROWS_OFF_BY_DEFAULT, a
  // test arm's rows: not in this start, their blocks come on top in a start with their keys 1).
  constexpr auto hook_blocks_bytes = [](bool rows_off_by_default) {
    size_t bytes = 0;
    for (const Site& site : SITES) {
      if (site.kind == SITE_HOOK
          && ((ROWS_OFF_BY_DEFAULT & RowBit(static_cast<Row>(site.row))) != 0) == rows_off_by_default) {
        bytes += LOADER_HOOK_BYTES;
      }
    }
    return bytes;
  };
  std::printf("  the loader's page: %#zx bytes taken (%#zx more with the rows off by default in), %#zx left for us in "
              "a real start\n",
              near_code_used - near_code_before, hook_blocks_bytes(true),
              LOADER_NEAR_CODE_BYTES - LOADER_OWN_NEAR_CODE_BYTES);
  Expect(near_code_used - near_code_before + hook_blocks_bytes(true)
             <= LOADER_NEAR_CODE_BYTES - LOADER_OWN_NEAR_CODE_BYTES,
         "dll: what one game run with every row in (the rows off by default too) takes of the loader's page fits what "
         "a real start leaves of it");
  // The same figure from the tables (a later hook needs no edit here): the loader's block for each hook, then the
  // soldier pool's hook, the scenery pool's, the vegetation pool's and the two detail pools' (each a step of its own
  // behind the game code row, outside SITES), the early soldier sort's two, the ground's two and the picking lists' one (pack_window.hpp),
  // then the fatigue memo's two (on by default, the page's last taker). It holds only with every row in but the rows off
  // by default.
  constexpr size_t HOOK_BLOCKS_BYTES = hook_blocks_bytes(false);
  // The plugin's own blocks in front of the game code row's stubs: each mid-function site's stub of a row on by default
  // (the soldier identity row's rigid part stubs are not written here), which cover the row's gap (with rows off the
  // gap's lead grows by at most what those rows no longer take).
  constexpr size_t OWN_CODE_BEFORE_STUBS = [] {
    size_t bytes = 0;
    for (const Site& site : SITES) {
      if (site.kind == SITE_MID && (ROWS_OFF_BY_DEFAULT & RowBit(static_cast<Row>(site.row))) == 0) {
        bytes += trampoline::MID_STUB_FIXED_BYTES + site.length;
      }
    }
    return bytes;
  }();
  static_assert(OWN_CODE_BEFORE_STUBS >= game_code::LEAD_GAP_BYTES,
                "every row's mid-function stubs cover the game code row's gap");
  // The plugin's own region, from its line: at or above the first 1 MiB boundary above the game (the bytes between
  // the game's end and that boundary are not taken), and the game's first byte reaches all of it.
  constexpr size_t OWN_REGION_BYTES = 0x10000;
  // The region's address in the last init's line that ends with `size_text`; 0: no such line.
  const auto own_region_logged = [](std::string_view size_text) {
    uintptr_t region = 0;
    for (const std::string& line : log_lines) {
      constexpr std::string_view OWN_REGION_LINE = "renodx_attila64: near code: the plugin's own blocks at ";
      if (line.starts_with(OWN_REGION_LINE) && line.ends_with(size_text)) {
        region = std::strtoull(line.c_str() + OWN_REGION_LINE.size(), nullptr, 16);
      }
    }
    return region;
  };
  const uintptr_t own_region = own_region_logged(", 0x10000 bytes");
  Expect(own_region >= ((api.game_hi + 0xfffff) & ~uintptr_t{0xfffff}) && own_region % OWN_REGION_BYTES == 0
             && trampoline::InJumpReach(api.game_lo, own_region + OWN_REGION_BYTES),
         "dll: the plugin's own blocks have a region of their own above the game, in reach of every site");
  // The region is code that nothing may write: each block's write opened and closed its own bytes.
  MEMORY_BASIC_INFORMATION own_region_memory = {};
  Expect(own_region != 0
             && VirtualQuery(reinterpret_cast<void*>(own_region), &own_region_memory, sizeof(own_region_memory)) != 0
             && own_region_memory.Protect == PAGE_EXECUTE_READ && own_region_memory.RegionSize == OWN_REGION_BYTES,
         "dll: after init the whole region is executable and not writable");
  Expect(!Logged("renodx_attila64: near code before the game code row: "),
         "dll: the blocks in front of the game code row's stubs are one run in the plugin's region (no hook block of "
         "the loader's page counts), noted for the first battle tick's compare");
  constexpr uint32_t EVERY_ROW = [] {
    uint32_t rows = 0;
    for (const Site& site : SITES) {
      rows |= RowBit(static_cast<Row>(site.row));
    }
    return rows & ~ROWS_OFF_BY_DEFAULT;
  }();
  Expect(plugin.block != nullptr && plugin.block->rows_applied == EVERY_ROW
             && near_code_used - near_code_before
                    == HOOK_BLOCKS_BYTES + ((5 + 2 + 2 + 1 + fatigue_memo::ENTRY_COUNT) * LOADER_HOOK_BYTES),
         "dll: with every row in but the rows off by default, one game run takes of the loader's page each hook's "
         "block, the soldier pool's hook, the scenery pool's hook, the vegetation pool's hook, the two detail pools' "
         "hooks, the early soldier sort's two hooks, the ground's two hooks, the picking lists' hook and the fatigue memo's "
         "two hooks, and "
         "nothing else");
  // The game code row's stubs, from where its first written site jumps to: in the plugin's region, right behind the
  // mid-function stubs (the region's first blocks) and its alignment, so a gap past the region's first byte.
  const Site& stub_site =
      *std::ranges::find_if(SITES, [](const Site& site) {
        return !game_code::STUBS[game_code::STUB_FORM_SSE2][site.label].code.empty();
      });
  int32_t stub_jump = 0;
  std::memcpy(&stub_jump, at(stub_site.address + 1), sizeof(stub_jump));
  const uintptr_t stubs_address =
      stub_site.address + trampoline::JUMP_BYTES + stub_jump - game_code::LAYOUT.offsets[stub_site.label];
  Expect(*at(stub_site.address) == 0xe9 && own_region != 0
             && stubs_address
                    == ((own_region + OWN_CODE_BEFORE_STUBS + (game_code::BLOCK_ALIGNMENT - 1))
                        & ~uintptr_t{game_code::BLOCK_ALIGNMENT - 1})
             && stubs_address - own_region >= game_code::LEAD_GAP_BYTES,
         "dll: the game code row's stubs are in the plugin's own region, right behind the mid-function stubs, at "
         "least the row's gap past the region's first byte");
  Expect(!Logged("grass draw: "), "grass draw: init finds the code that was read, the early return is on");

  // The sprite site in the game's own code, with the DLL's stub and handler: a bed enters where the game loads the
  // soldier's display tables (0xa50411), the game's code picks the size's two floats through its own jump table, makes
  // the random value - 0.5, runs into the site and stores the result; the instruction after the store is replaced by
  // a jump back to the bed. The soldier's record is r13; with a linked record at +0xd8 the size and the random value
  // come from that record's +0x20, the tables still from the soldier's.
  constexpr uintptr_t SPRITE_ENTER = 0xa50411;
  constexpr uintptr_t SPRITE_LEAVE = 0xa504ad;
  constexpr size_t RECORD_SIZE = 0xc;
  constexpr size_t RECORD_RANDOM = 0xe0;
  constexpr size_t SOLDIER_LINK = 0xd8;
  constexpr size_t LINK_RECORD = 0x20;
  auto* bed_code = static_cast<uint8_t*>(api.code_near_game(MID_BED_CAPACITY + SPRITE_BED_TAIL.size()));
  DWORD protection = 0;
  Expect(plugin.block != nullptr && bed_code != nullptr
             && VirtualProtect(at(SPRITE_ENTER), SPRITE_LEAVE + 5 - SPRITE_ENTER, PAGE_EXECUTE_READWRITE, &protection) != FALSE,
         "sprite run: the bed's memory, the game's code executable");
  if (plugin.block != nullptr && bed_code != nullptr && protection != 0) {
    uintptr_t capture = 0;
    WriteMidBed(bed_code, {}, SPRITE_ENTER, 0x100, 0, SPRITE_BED_TAIL, &capture);
    const auto back = static_cast<uint32_t>(capture - (SPRITE_LEAVE + 5));
    *at(SPRITE_LEAVE) = 0xe9;
    std::memcpy(at(SPRITE_LEAVE + 1), &back, sizeof(back));
    FlushInstructionCache(GetCurrentProcess(), at(SPRITE_ENTER), SPRITE_LEAVE + 5 - SPRITE_ENTER);

    const std::array<float, 4> distances = {90.f, 110.f, 200.f, 1000.f};
    const std::array<float, 4> fade_widths = {22.5f, 27.5f, 50.f, 250.f};
    std::array<uint8_t, 0x400> display = {};
    std::array<uint8_t, 0x120> soldier = {};
    std::array<uint8_t, 0x120> linked = {};
    std::array<uint8_t, 0x28> link = {};
    std::memcpy(display.data() + DISPLAY_SPRITE_DISTANCES, distances.data(), sizeof(distances));
    std::memcpy(display.data() + DISPLAY_SPRITE_DISTANCES + 0x10, fade_widths.data(), sizeof(fade_widths));
    const auto put_pointer = [](uint8_t* to, const uint8_t* pointer) { std::memcpy(to, &pointer, sizeof(pointer)); };
    put_pointer(soldier.data() + SOLDIER_DISPLAY, display.data());
    put_pointer(link.data() + LINK_RECORD, linked.data());
    Block* shared = plugin.block;
    // One soldier through the game's code: true when the game stored `expected` bit for bit (and holds it in xmm0),
    // rax and rcx point at the size's two floats, and every other register and the red zone are as they went in.
    const auto sprite_once = [&](bool through_link, uint32_t size, float random, bool alive, float expected) {
      // The record the game must not read holds another size and random value.
      const uint32_t other_size = (size + 1) % 4;
      const float other_random = random + 0.125f;
      std::memcpy((through_link ? linked : soldier).data() + RECORD_SIZE, &size, sizeof(size));
      std::memcpy((through_link ? linked : soldier).data() + RECORD_RANDOM, &random, sizeof(random));
      std::memcpy((through_link ? soldier : linked).data() + RECORD_SIZE, &other_size, sizeof(other_size));
      std::memcpy((through_link ? soldier : linked).data() + RECORD_RANDOM, &other_random, sizeof(other_random));
      put_pointer(soldier.data() + SOLDIER_LINK, (through_link ? link.data() : nullptr));
      soldier[SOLDIER_FLAGS] = static_cast<uint8_t>(0x52 | (alive ? SOLDIER_ALIVE : 0));
      Registers in;
      for (size_t number = 0; number < in.gpr.size(); ++number) {
        in.gpr[number] = 0x0101010101010101 * (number + 1);
      }
      in.gpr[13] = reinterpret_cast<uintptr_t>(soldier.data());
      in.flags = 0x202;
      for (size_t number = 0; number < in.xmm.size(); ++number) {
        in.xmm[number].fill(static_cast<uint8_t>(0x30 + number));
      }
      Registers out;
      reinterpret_cast<MidBed>(bed_code)(&in, &out);
      Registers kept = in;
      const size_t table_entry = DISPLAY_SPRITE_DISTANCES + (((size < 4) ? size : 0) * sizeof(float));
      kept.gpr[0] = reinterpret_cast<uintptr_t>(display.data() + table_entry + 0x10);
      kept.gpr[1] = reinterpret_cast<uintptr_t>(display.data() + table_entry);
      kept.gpr[4] = out.gpr[4];  // rsp: the bed's own
      kept.flags = out.flags;    // the game's size compare
      kept.slot = std::bit_cast<uint32_t>(expected);
      kept.red_zone.fill(in.gpr[7]);
      kept.xmm[0] = {};  // the game's movss load clears the rest of xmm0
      std::memcpy(kept.xmm[0].data(), &expected, sizeof(expected));
      return out == kept;
    };
    bool neutral = sprite_once(false, 1, 0.75f, true, ((0.75f + -0.5f) * fade_widths[1]) + distances[1])
                   && !Logged("SPRITE_DISTANCE: first call");
    bool capped = true;
    bool dead_scaled = true;
    for (const bool through_link : {false, true}) {
      for (const uint32_t size : {0u, 1u, 2u, 3u, 7u}) {
        const size_t entry = (size < 4) ? size : 0;
        const float spread = (0.75f + -0.5f) * fade_widths[entry];
        const float game = spread + distances[entry];
        const float cap = std::min(game, (SOLDIER_HEIGHTS[entry] * 20.f) + spread);
        neutral = neutral && sprite_once(through_link, size, 0.75f, true, game) && sprite_once(through_link, size, 0.75f, false, game);
        shared->scales[SCALE_SPRITE_DISTANCE].store(20.f);
        shared->scales_active.fetch_or(1u << SCALE_SPRITE_DISTANCE);
        capped = capped && cap < game && sprite_once(through_link, size, 0.75f, true, cap)
                 && sprite_once(through_link, size, 0.75f, false, cap);
        shared->scales[SCALE_DEAD_UNITS].store(0.5f);
        shared->scales_active.fetch_or(1u << SCALE_DEAD_UNITS);
        dead_scaled = dead_scaled && sprite_once(through_link, size, 0.75f, false, cap * 0.5f)
                      && sprite_once(through_link, size, 0.75f, true, cap);
        shared->scales_active.fetch_and(~(1u << SCALE_SPRITE_DISTANCE));
        dead_scaled = dead_scaled && sprite_once(through_link, size, 0.75f, false, game * 0.5f)
                      && sprite_once(through_link, size, 0.75f, true, game);
        shared->scales_active.store(0);
        shared->scales[SCALE_SPRITE_DISTANCE].store(NEUTRAL_SCALES[SCALE_SPRITE_DISTANCE]);
        shared->scales[SCALE_DEAD_UNITS].store(NEUTRAL_SCALES[SCALE_DEAD_UNITS]);
      }
    }
    Expect(neutral, "sprite run: neutral, the game's code makes the game's distance for sizes 0-3 and a size past 3, "
                    "from the soldier's record and from its linked one");
    Expect(capped && Logged("SPRITE_DISTANCE: first call"),
           "sprite run: the cap by the size's height, the size found from the game's own rcx; the first-call line");
    Expect(dead_scaled, "sprite run: a dead soldier's distance x its scale, with the cap and alone; a living one's not");
  }

  // The hand-over row's two points in the game's own code, with the DLL's stubs and handlers: the only run of the
  // DLL's own stubs at the points, so the proof of the gate word and mask the DLL gave each. A bed enters at the site
  // with r14 = a scene; the instruction after the site is replaced by a jump back to the bed (nothing is put back: the
  // next case maps the game file again; the first point's jump back lies in front of the second point's site, which
  // holds the DLL's jump by then). The site's two instructions run whatever the gate says:
  // - the first point's leave the scene's object (its qword at +8) in rdi and that object's first qword in rax;
  // - the second point's leave the scene's object at +0x10 in rax and that object's qword at +0xb8 in rcx.
  std::array<uint64_t, 0x18> point_object = {};
  point_object.front() = 0x0123456789abcdef;
  point_object.back() = 0xfedcba9876543210;
  static_assert((point_object.size() - 1) * sizeof(uint64_t) == 0xb8);
  const auto point_object_address = reinterpret_cast<uintptr_t>(point_object.data());
  const std::array<uint64_t, 3> point_scene = {0, point_object_address, point_object_address};
  struct PointRun {
    SiteLabel label = LABEL_COUNT;
    uint32_t bit = 0;  // the point's own bit of core_wanted
    // The two registers the site's instructions load, by number, and what they hold after them.
    std::array<size_t, 2> loaded = {};
    std::array<uint64_t, 2> values = {};
  };
  for (const PointRun& run :
       {PointRun{.label = LABEL_HANDOVER_POINT_1,
                 .bit = CORE_HAND_OVER_POINT,
                 .loaded = {7, 0},
                 .values = {point_object_address, point_object.front()}},
        PointRun{.label = LABEL_HANDOVER_POINT_2,
                 .bit = CORE_HAND_OVER_POINT_2,
                 .loaded = {0, 1},
                 .values = {point_object_address, point_object.back()}}}) {
    const Site& point_site = SITES[run.label];
    const uintptr_t point_leave = uintptr_t{point_site.address} + point_site.length;
    auto* point_bed = static_cast<uint8_t*>(api.code_near_game(MID_BED_CAPACITY));
    // Each check's name with the point's site in front.
    const auto named = [&](const char* what) { return std::string(LABEL_WORDS[run.label]) + " run: " + what; };
    protection = 0;
    Expect(plugin.block != nullptr && point_bed != nullptr
               && VirtualProtect(at(point_leave), 5, PAGE_EXECUTE_READWRITE, &protection) != FALSE,
           named("the bed's memory, the game's code executable").c_str());
    if (plugin.block == nullptr || point_bed == nullptr || protection == 0) continue;
    uintptr_t capture = 0;
    WriteMidBed(point_bed, {}, point_site.address, 0x100, 0, {}, &capture);
    const auto back = static_cast<uint32_t>(capture - (point_leave + 5));
    *at(point_leave) = 0xe9;
    std::memcpy(at(point_leave + 1), &back, sizeof(back));
    FlushInstructionCache(GetCurrentProcess(), at(point_leave), 5);

    // One pass of the site: true when the two loaded registers hold the site's result and every other register, the
    // flags (all six status flags set going in) and the red zone are as they went in.
    const auto point_once = [&] {
      Registers in;
      for (size_t number = 0; number < in.gpr.size(); ++number) {
        in.gpr[number] = 0x0101010101010101 * (number + 1);
      }
      in.gpr[14] = reinterpret_cast<uintptr_t>(point_scene.data());
      in.flags = 0x202 | 0x8d5;
      for (size_t number = 0; number < in.xmm.size(); ++number) {
        in.xmm[number].fill(static_cast<uint8_t>(0x30 + number));
      }
      Registers out;
      reinterpret_cast<MidBed>(point_bed)(&in, &out);
      Registers kept = in;
      kept.gpr[run.loaded[0]] = run.values[0];
      kept.gpr[run.loaded[1]] = run.values[1];
      kept.gpr[4] = out.gpr[4];  // rsp: the bed's own
      kept.red_zone.fill(in.gpr[7]);
      return out == kept;
    };
    const auto first_calls = [&] {
      const std::string first_call = std::string("renodx_attila64: ") + LABEL_WORDS[run.label] + ": first call";
      const std::shared_lock lock(log_mutex);
      return std::ranges::count_if(
          log_lines, [&](const std::string& line) { return line.find(first_call) != std::string::npos; });
    };
    Block* shared = plugin.block;
    // The default start holds the first point's bit (the row on by default, ATN 12-15) and not the second's; each run
    // starts from it with its own bit clear, so its gate is closed.
    const uint32_t wanted_default = shared->core_wanted.load();
    Expect(((wanted_default & run.bit) != 0) == (run.label == LABEL_HANDOVER_POINT_1),
           named("the default start: the first point's bit in core_wanted, the second's not").c_str());
    shared->core_wanted.store(wanted_default & ~run.bit);
    Expect(point_once() && first_calls() == 0,
           named("the gate closed: the game's two instructions, no call of the handler").c_str());
    const uint32_t scales_before = shared->scales_active.exchange(~0u);
    const uint32_t wanted_before = shared->core_wanted.exchange(~run.bit);
    Expect(point_once() && first_calls() == 0,
           named("every scale bit and every other bit of core_wanted (the other point's too) do not open the gate")
               .c_str());
    shared->scales_active.store(scales_before);
    shared->core_wanted.store(wanted_before | run.bit);
    Expect(point_once() && point_once() && first_calls() == 1,
           named("the point's own bit opens the gate: the DLL's handler runs (its first-call line, once) and the "
                 "site's result is the same")
               .c_str());
    shared->core_wanted.store(wanted_before);
    Expect((wanted_before & run.bit) == 0 && point_once() && first_calls() == 1,
           named("the bit clear again closes the gate").c_str());
    shared->core_wanted.store(wanted_default);
  }

  // The engine rows at the game's start, each case on another copy of the DLL (its own module and globals, in its own
  // folder beside this exe) with the game file mapped again.
  wchar_t exe_dir_wide[MAX_PATH];
  GetModuleFileNameW(nullptr, exe_dir_wide, MAX_PATH);
  *std::wcsrchr(exe_dir_wide, L'\\') = L'\0';
  const auto copy_on_the_game_again = [&](const wchar_t* folder) {
    Expect(MapGameElf(argv[2], &image) == 0, "engine rows: the game file maps again");
    WriteTweakObjects();
    WriteLoaderGuards();
    const std::wstring copy_dir = std::wstring(exe_dir_wide) + L"\\" + folder;
    CreateDirectoryW(copy_dir.c_str(), nullptr);
    const std::wstring copy = copy_dir + L"\\" + MODULE_NAME;
    Expect(CopyFileW(argv[1], copy.c_str(), FALSE) != FALSE, "engine rows: a copy of the plugin DLL");
    return LoadPlugin(copy.c_str());
  };
  // An engine row that the game's start turned off stays off at a later call of its hook: the row no longer reads
  // its switch, so its lane does not go from "code differs" to "off". The two hooks' ways in are read from the sites'
  // jumps (fake_loader.hpp FakeHook: the way in 16 bytes after the trampoline's start), and each trampoline starts
  // with a ret from then on, so the game's function a hook passes the call to is that ret.
  const auto engine_ways_in = [&] {
    std::array<uintptr_t, 2> ways_in = {SITES[LABEL_PAIRS_ENTRY].address, SITES[LABEL_CONTACT_ENTRY].address};
    for (uintptr_t& way_in : ways_in) {
      int32_t to_way_in = 0;
      std::memcpy(&to_way_in, at(way_in + 1), sizeof(to_way_in));
      way_in += 5 + to_way_in;
      *at(way_in - 16) = 0xc3;
    }
    return ways_in;
  };
  const auto hooks_leave_the_lanes = [&](const Plugin& plugin, const std::array<uintptr_t, 2>& ways_in) {
    plugin.block->core_wanted.fetch_and(~(CORE_STEP | CORE_SPLIT));
    std::array<uint8_t, 0x20> dummy_manager = {};
    for (const uintptr_t way_in : ways_in) {
      reinterpret_cast<PairsFn>(way_in)(dummy_manager.data());
    }
    return plugin.block->engine_status.load()
           == ((uint32_t{ENGINE_CODE_DIFFERS} << ENGINE_STEP_SHIFT) | (uint32_t{ENGINE_CODE_DIFFERS} << ENGINE_SPLIT_SHIFT)
               | HAND_OVER_DIFFERS);
  };
  // The battle step row reads the game's code again at the game's start: one byte of that code changed between the
  // copy's init and its game start. The contact split row the same, here with its install key 1 (a ReShade.ini beside
  // this exe for the one init): the row's bit is set and its lane waits for the first tick; its changed byte is the
  // per-object function's first.
  {
    const Plugin second = copy_on_the_game_again(L"game_start_case");
    const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
    WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[ROW_CONTACT_SPLIT], L"1", ini_path.c_str());
    Expect(second.init != nullptr && second.init(&api) == 0
               && second.block->engine_status.load()
                      == ((uint32_t{ENGINE_NOT_USED_YET} << ENGINE_STEP_SHIFT)
                          | (uint32_t{ENGINE_NOT_USED_YET} << ENGINE_SPLIT_SHIFT) | HAND_OVER_WAITS),
           "battle step, contact split: a second copy's init on the game file mapped again");
    DeleteFileW(ini_path.c_str());
    Expect(second.block != nullptr && second.block->core_wanted.load() == CORE_WANTED_DEFAULT
               && !Logged("contact split: "),
           "contact split: its install key 1 keeps the row's bit (the build's default holds it), and nothing else");
    if (second.init != nullptr) {
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      *at(battle_step::CODE_RANGES.back().address) ^= 1;
      *at(battle_step::CONTACT_OBJECT_STEP) ^= 1;
      // The hand-over row the same: a byte of the code its unit copies (the last one of the frame handler's pass).
      *at(hand_over::CODE_RANGES.front().address + hand_over::CODE_RANGES.front().length - 1) ^= 1;
      second.game_started(&api);
      Expect(((second.block->engine_status.load() >> ENGINE_STEP_SHIFT) & ENGINE_LANE_MASK) == ENGINE_CODE_DIFFERS
                 && Logged("renodx_attila64: battle step: game code differs (") && second.block->rows_changed.load() == 0,
             "battle step: code changed after init is found at the game's start, with the row's line");
      Expect(second.block->engine_status.load()
                     == ((uint32_t{ENGINE_CODE_DIFFERS} << ENGINE_STEP_SHIFT)
                         | (uint32_t{ENGINE_CODE_DIFFERS} << ENGINE_SPLIT_SHIFT) | HAND_OVER_DIFFERS)
                 && Logged("renodx_attila64: contact split: off (game code differs at 0x803e70+0x0)"),
             "contact split: code changed after init is found at the game's start, with the row's line and the place");
      Expect(Logged("renodx_attila64: hand-over: game code differs (0x571090+0x21d)")
                 && second.block->rows_changed.load() == 0,
             "hand-over: code changed after init is found at the game's start, with the row's line (lane above)");
      Expect(hooks_leave_the_lanes(second, engine_ways_in()),
             "engine rows: a row off for changed code stays off at its hook's next call");
    }
  }
  // A byte of each engine row's own jump changed between init and the game's start: the site's line, the row off
  // from there on, and no code line, since the game's code is still the code that was read.
  {
    const Plugin third = copy_on_the_game_again(L"site_changed_case");
    Expect(third.init != nullptr && third.init(&api) == 0, "engine rows: a third copy's init");
    if (third.init != nullptr) {
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      const std::array<uintptr_t, 2> ways_in = engine_ways_in();
      *at(SITES[LABEL_PAIRS_ENTRY].address + 1) ^= 1;
      *at(SITES[LABEL_CONTACT_ENTRY].address + 1) ^= 1;
      *at(SITES[LABEL_HANDOVER_POINT_1].address + 1) ^= 1;
      third.game_started(&api);
      Expect(third.block->rows_changed.load()
                     == (RowBit(ROW_BATTLE_STEP) | RowBit(ROW_CONTACT_SPLIT) | RowBit(ROW_HAND_OVER))
                 && third.block->engine_status.load()
                        == ((uint32_t{ENGINE_CODE_DIFFERS} << ENGINE_STEP_SHIFT)
                            | (uint32_t{ENGINE_CODE_DIFFERS} << ENGINE_SPLIT_SHIFT) | HAND_OVER_DIFFERS)
                 && Logged("renodx_attila64: site PAIRS_ENTRY changed after we patched it")
                 && Logged("renodx_attila64: site CONTACT_ENTRY changed after we patched it")
                 && Logged("renodx_attila64: site HANDOVER_POINT_1 changed after we patched it")
                 && !Logged("battle step: ") && !Logged("contact split: ") && !Logged("hand-over: game code differs"),
             "engine rows: a site changed after init turns its row off at the game's start, without a code line");
      Expect(hooks_leave_the_lanes(third, ways_in),
             "engine rows: a row off for a changed site stays off at its hook's next call");
    }
  }
  // The same for the hand-over row's second point alone: its row off, the other engine rows as they were.
  {
    const Plugin late_point_copy = copy_on_the_game_again(L"site_changed_case_2");
    Expect(late_point_copy.init != nullptr && late_point_copy.init(&api) == 0, "engine rows: a copy's init");
    if (late_point_copy.init != nullptr) {
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      *at(SITES[LABEL_HANDOVER_POINT_2].address + 1) ^= 1;
      late_point_copy.game_started(&api);
      Expect(ROW_HAND_OVER == 16 && late_point_copy.block->rows_changed.load() == RowBit(ROW_HAND_OVER)
                 && late_point_copy.block->engine_status.load()
                        == ((uint32_t{ENGINE_NOT_USED_YET} << ENGINE_STEP_SHIFT)
                            | (uint32_t{ENGINE_NOT_USED_YET} << ENGINE_SPLIT_SHIFT) | HAND_OVER_DIFFERS)
                 && Logged("renodx_attila64: site HANDOVER_POINT_2 changed after we patched it")
                 && !Logged("HANDOVER_POINT_1 changed") && !Logged("hand-over: game code differs"),
             "hand-over: the second point's site changed after init turns the row off at the game's start, without a "
             "code line");
    }
  }
  // The contact split's pin: a byte inside one of the other mod's windows (the first one's, and the fifth's in another
  // function) is neither the game's nor that mod's known byte. Changed before the copy's init, or between its init and
  // its game start: the row's lane says another mod, with one line per window; the battle step's lane is its own.
  for (const bool before_init : {true, false}) {
    const Plugin pinned = copy_on_the_game_again((before_init ? L"other_mod_init_case" : L"other_mod_start_case"));
    // The other mod's windows by their key (the masks with more than one allowed value), not by their place: our own
    // sites' masks stand among them in the list.
    const auto change_windows = [&] {
      size_t window = 0;
      for (const battle_step::ContactMask& mask : battle_step::CONTACT_MASKS) {
        if (mask.value_count <= 1) continue;
        if (window == 0 || window == 4) {
          *at(mask.start + 5) ^= 1;
        }
        ++window;
      }
    };
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    if (before_init) {
      change_windows();
    }
    Expect(pinned.init != nullptr && pinned.init(&api) == 0
               && pinned.block->engine_status.load()
                      == ((uint32_t{ENGINE_NOT_USED_YET} << ENGINE_STEP_SHIFT) | (uint32_t{(before_init ? ENGINE_OTHER_MOD : ENGINE_NOT_USED_YET)} << ENGINE_SPLIT_SHIFT)
                          | HAND_OVER_WAITS),
           "pin: a copy's init, the contact split's lane 'another mod' with a window changed before it");
    if (pinned.init != nullptr) {
      if (!before_init) {
        change_windows();
      }
      pinned.game_started(&api);
      Expect(pinned.block->engine_status.load()
                     == ((uint32_t{ENGINE_NOT_USED_YET} << ENGINE_STEP_SHIFT) | (uint32_t{ENGINE_OTHER_MOD} << ENGINE_SPLIT_SHIFT)
                         | HAND_OVER_WAITS)
                 && Logged("renodx_attila64: contact split: off (another mod changed the game code at 0x773ba6: hash 0x")
                 && Logged("renodx_attila64: contact split: off (another mod changed the game code at 0x78c91d: hash 0x")
                 && Logged("is not one this plugin checked (the game's, PerfFix 7.5's or 7.7.1's))")
                 // No row's own "game code differs" line (the soldier pool's is its unbuilt object's: fake_loader.hpp).
                 && !Logged("battle step: game code differs") && !Logged("contact split: off (game code differs")
                 && !Logged("hand-over: game code differs") && !Logged("node clears: game code differs"),
             "pin: a changed window gives the lane 'another mod' and each window's line, at init and at the game's start");
      std::array<uint8_t, 0x20> dummy_manager = {};
      pinned.block->core_wanted.fetch_or(CORE_SPLIT);
      reinterpret_cast<PairsFn>(engine_ways_in()[1])(dummy_manager.data());
      Expect(((pinned.block->engine_status.load() >> ENGINE_SPLIT_SHIFT) & ENGINE_LANE_MASK) == ENGINE_OTHER_MOD,
             "pin: the row stays off for another mod at its hook's next call, switched on or not");
    }
  }

  // A call site the loader refuses is out alone (its group, R-1596), on the game file: its contact mask keeps the
  // game's value while the other call sites' masks hold their written bytes' hashes, and the contact split's code
  // check passes with that mix, at init and at the game's start. The pin cases above are this one's control.
  {
    const auto masked = [](const CallSite& call) {
      return std::ranges::any_of(battle_step::CONTACT_MASKS, [&call](const battle_step::ContactMask& mask) {
        return mask.start == SITES[call.label].address;
      });
    };
    const Site& refused = SITES[std::ranges::find_if(CALL_SITES, masked)->label];
    const Site& written = SITES[std::ranges::find_if(CALL_SITES.rbegin(), CALL_SITES.rend(), masked)->label];
    const Plugin mixed = copy_on_the_game_again(L"mask_mix_case");
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    char refused_line[128];
    std::snprintf(refused_line, sizeof(refused_line), "site %s %#x: skipped (WRITE_FAILED)", LABEL_WORDS[refused.label],
                  refused.address);
    char written_line[128];
    std::snprintf(written_line, sizeof(written_line), "site %s %#x: applied", LABEL_WORDS[written.label],
                  written.address);
    constexpr uint32_t LANES_UNUSED = (uint32_t{ENGINE_NOT_USED_YET} << ENGINE_STEP_SHIFT)
                                      | (uint32_t{ENGINE_NOT_USED_YET} << ENGINE_SPLIT_SHIFT) | HAND_OVER_WAITS;
    static uintptr_t refused_address = 0;
    refused_address = refused.address;
    refused_patch = [](uintptr_t at) { return at == refused_address; };
    const int mixed_result = ((mixed.init != nullptr) ? mixed.init(&api) : -1);
    refused_patch = nullptr;
    Expect(mixed_result == 0 && refused.label != written.label && Logged(refused_line) && Logged(written_line)
               && mixed.block->engine_status.load() == LANES_UNUSED && !Logged("contact split: off"),
           "mask mix: a refused call site keeps the game's mask value beside the written sites' and the contact "
           "split's code check passes at init");
    // The refused site comes before the two list append entries, which are written all the same.
    Expect(refused.address != 0x6b7f50 && refused.address != 0x6877b0
               && Logged("renodx_attila64: site PB_ENTRY_6B7F50 0x6b7f50: applied")
               && Logged("renodx_attila64: site PB_ENTRY_6877B0 0x6877b0: applied"),
           "mask mix: with an earlier call site refused both list append entries are written");
    if (mixed_result == 0) {
      mixed.game_started(&api);
      Expect(mixed.block->engine_status.load() == LANES_UNUSED && !Logged("contact split: off"),
             "mask mix: the check passes at the game's start too");
    }
  }
  // The list append entries' masks where the entries are not written: their forms without a slot (the loader's page
  // gives the eight forms before them their slots: the requests for 14, 13, 12, 11, 10 and 9 slots refused), and the
  // add-on's value key 0. The masks keep the game's values over the game's bytes, and the check passes at init and at
  // the game's start.
  for (const bool no_slots : {true, false}) {
    const Plugin unwritten = copy_on_the_game_again((no_slots ? L"entry_no_slot_case" : L"entry_value_0_case"));
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
    if (no_slots) {
      // The slots from the fake loader's page, which refuses them (the test key OwnNearCodeArm 0).
      WritePrivateProfileStringW(INI_SECTION, INI_OWN_NEAR_CODE_ARM, L"0", ini_path.c_str());
      refused_code = [](size_t n) { return n == 119 || n == 111 || n == 103 || n == 95 || n == 87 || n == 79; };
    } else {
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FASTER_GAME_CODE, L"0", ini_path.c_str());
    }
    const int result = ((unwritten.init != nullptr) ? unwritten.init(&api) : -1);
    refused_code = nullptr;
    DeleteFileW(ini_path.c_str());
    const char* words = (no_slots ? "checked (check only)" : "checked (value 0)");
    Expect(result == 0 && Logged((std::string("renodx_attila64: site PB_ENTRY_6B7F50 0x6b7f50: ") + words).c_str())
               && Logged((std::string("renodx_attila64: site PB_ENTRY_6877B0 0x6877b0: ") + words).c_str())
               && Logged("slots asked 71 B, granted 8 of 13 forms)") == no_slots && *at(0x6b7f50) == 0x41
               && *at(0x6877b0) == 0x41 && !Logged("contact split: off"),
           "list append entries: without a slot for their forms, or with the value key 0, they are only checked and "
           "the contact split's check passes on the game's bytes at init");
    if (result == 0) {
      unwritten.game_started(&api);
      Expect(!Logged("contact split: off") && !Logged("PB_ENTRY_6B7F50 changed") && !Logged("PB_ENTRY_6877B0 changed"),
             "list append entries: and at the game's start");
    }
  }
  // The square root step with its own value key 0 (the add-on's Faster Square Roots off): every site counted and left
  // as the game's call or jmp to the import's PLT entry, so the game calls the loader's function there as it does
  // without the plugin; the row stays in, and the game's start says nothing of the sites.
  {
    const Plugin unwritten = copy_on_the_game_again(L"sqrt_key_0_case");
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SQRT_IN_PLACE, L"0", ini_path.c_str());
    const int result = ((unwritten.init != nullptr) ? unwritten.init(&api) : -1);
    DeleteFileW(ini_path.c_str());
    std::snprintf(sqrt_line, sizeof(sqrt_line),
                  "renodx_attila64: game code: sqrt sites %zu of %zu checked (SqrtInPlace 0)", SQRT_SITE_COUNT,
                  SQRT_SITE_COUNT);
    Expect(result == 0 && Logged(sqrt_line) && !Logged("sqrt sites not written") && !Logged(" us, shim attila64+")
               && sqrt_sites_holding(false) == SQRT_SITE_COUNT && sqrt_sites_holding(true) == 0
               && unwritten.block != nullptr && (unwritten.block->rows_applied & RowBit(ROW_GAME_CODE)) != 0,
           "sqrt: with SqrtInPlace 0 every site is counted and keeps the game's call to the loader's function, the "
           "game code row in");
    if (result == 0) {
      unwritten.game_started(&api);
      Expect(!Logged("game started: sqrt sites") && !Logged("sqrt sites changed"),
             "sqrt: with SqrtInPlace 0 the game's start says nothing of the sites");
    }
  }
  // The plugin's own region for its blocks near the game, where it cannot be had or runs out. No free memory in a
  // jump's reach above the game (every free piece there reserved by the test first): one line, every block of ours
  // left out in its step's own words, init goes on. And a region that hands out only its first 0x100 bytes (the test
  // key's value): the blocks behind that are left out the same way. That region is the first free one from the
  // boundary up, as the test finds it before init: the search stops at the first region it gets.
  for (const bool none : {true, false}) {
    const Plugin short_of_code = copy_on_the_game_again((none ? L"own_region_none_case" : L"own_region_small_case"));
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
    std::vector<void*> reserved;
    if (none) {
      constexpr uintptr_t GRANULARITY = 0x10000;
      const uintptr_t reach_end = api.game_lo + 0x80000000ull;
      MEMORY_BASIC_INFORMATION region = {};
      for (uintptr_t address = (api.game_hi + 0xfffff) & ~uintptr_t{0xfffff};
           address < reach_end && VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region)) != 0;
           address = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize) {
        if (region.State != MEM_FREE) continue;
        const uintptr_t first = (reinterpret_cast<uintptr_t>(region.BaseAddress) + (GRANULARITY - 1)) & ~(GRANULARITY - 1);
        const uintptr_t last = std::min(reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize, reach_end);
        if (first >= last) continue;
        void* taken = VirtualAlloc(reinterpret_cast<void*>(first), last - first, MEM_RESERVE, PAGE_NOACCESS);
        Expect(taken != nullptr, "own region: the test reserves a free piece above the game");
        reserved.push_back(taken);
      }
    } else {
      WritePrivateProfileStringW(INI_SECTION, INI_OWN_NEAR_CODE_ARM, L"256", ini_path.c_str());
    }
    uintptr_t first_free = 0;
    MEMORY_BASIC_INFORMATION candidate = {};
    for (uintptr_t base = (api.game_hi + 0xfffff) & ~uintptr_t{0xfffff};
         first_free == 0 && trampoline::InJumpReach(api.game_lo, base + OWN_REGION_BYTES); base += OWN_REGION_BYTES) {
      if (VirtualQuery(reinterpret_cast<void*>(base), &candidate, sizeof(candidate)) != 0
          && candidate.State == MEM_FREE && candidate.RegionSize >= OWN_REGION_BYTES) {
        first_free = base;
      }
    }
    const int result = ((short_of_code.init != nullptr) ? short_of_code.init(&api) : -1);
    if (!none) {
      Expect(first_free != 0 && own_region_logged(", 0x100 bytes") == first_free,
             "own region: the region is the first free 64 KiB from the boundary above the game up");
    }
    for (void* taken : reserved) {
      VirtualFree(taken, 0, MEM_RELEASE);
    }
    DeleteFileW(ini_path.c_str());
    Expect(result == 0 && Logged("near code: no free memory in reach above the game") == none
               && Logged("near code: the plugin's own blocks at ") != none && (none || Logged(", 0x100 bytes"))
               && Logged("NO_MEMORY")
               && *at(0x6b7f50) == 0x41 && *at(0x6877b0) == 0x41,
           (none ? "own region: without free memory in reach above the game the one line says so, the blocks are "
                   "left out (NO_MEMORY) and init goes on"
                 : "own region: a region that hands out 0x100 bytes leaves the blocks behind them out (NO_MEMORY)"));
  }
  // Between init and the game's start: one written entry's bytes back to the game's (its mask still holds the
  // written bytes' value), and in another copy one byte of the 16-bit append's function far behind its entry. Each is
  // found at the game's start: the site's line, and the contact split's line with the place (the entry by its mask,
  // as code nobody checked; the byte behind it as the game's code).
  for (const bool entry_back : {true, false}) {
    const Plugin changed = copy_on_the_game_again((entry_back ? L"entry_back_case" : L"entry_function_case"));
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    const int result = ((changed.init != nullptr) ? changed.init(&api) : -1);
    Expect(result == 0 && Logged("renodx_attila64: site PB_ENTRY_6B7F50 0x6b7f50: applied") && !Logged("contact split: off"),
           "list append entries: a copy's init writes the entry and the check holds");
    if (result != 0) continue;
    if (entry_back) {
      std::memcpy(at(0x6b7f50), SITES[LABEL_PB_ENTRY_6B7F50].window.data() + SITE_MARGIN, 6);
    } else {
      *at(0x6b7f69) ^= 1;
    }
    changed.game_started(&api);
    Expect(Logged("renodx_attila64: site PB_ENTRY_6B7F50 changed after we patched it") && !Logged("PB_ENTRY_6877B0 changed")
               && Logged((entry_back ? "renodx_attila64: contact split: off (another mod changed the game code at 0x6b7f50: hash 0x"
                                     : "renodx_attila64: contact split: off (game code differs at 0x6b7f50+0x10)")),
           "list append entries: the entry's bytes set back, or a byte of its function changed, after init is found "
           "at the game's start by the site's line and the contact split's");
  }

  // Two Shadow Cascades Under Rays on the game file, each case a copy's init on the file mapped again (a ReShade.ini
  // beside this exe for the one init, the DirectX 11 route by the loader's test switch): the key, a byte changed
  // before the init, and what the row's seven sites hold after it.
  {
    constexpr std::array<SiteLabel, 4> CASCADE_LABELS = {LABEL_SHADOW_COUNT_HIGH, LABEL_SHADOW_EXTRA_HIGH, LABEL_SHADOW_COUNT_MAX,
                                                         LABEL_SHADOW_EXTRA_MAX};
    constexpr std::array<uint32_t, 4> GAME_CASCADES = {3, 1, 4, 2};
    constexpr std::array<uint32_t, 4> TWO_CASCADES = {2, 0, 2, 0};
    struct CascadeCase {
      const wchar_t* folder;
      const wchar_t* key;
      uintptr_t changed_byte;  // 0: none
      bool row_in;
      std::array<uint32_t, 4> cascades;
      const char* line;
    };
    const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
    SetEnvironmentVariableA(tweaks::ROUTE_VARIABLE, "1");
    for (const CascadeCase& cascade_case : {
             CascadeCase{L"cascades_1", L"1", 0, true, TWO_CASCADES, "renodx_attila64: shadow cascades 2: patched"},
             CascadeCase{L"cascades_0", L"0", 0, true, GAME_CASCADES, "renodx_attila64: shadow cascades: game's counts"},
             CascadeCase{L"cascades_differs", L"1", SITES[LABEL_SHADOW_EXTRA_MAX].address, false, GAME_CASCADES,
                         "renodx_attila64: site SHADOW_EXTRA_MAX 0x30e4717: skipped (DIFFERS)"},
             CascadeCase{L"cascades_medium", L"1", MEDIUM_CASCADES_ADDRESS + MEDIUM_COUNT_OFFSET, false, GAME_CASCADES,
                         "renodx_attila64: shadow cascades: Medium's own writes at 0x30e4751 are not the game's, "
                         "the shadow map row stays out"},
         }) {
      const Plugin copy = copy_on_the_game_again(cascade_case.folder);
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SHADOW_CASCADES, cascade_case.key, ini_path.c_str());
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      if (cascade_case.changed_byte != 0) {
        *at(cascade_case.changed_byte) ^= 1;
      }
      const bool init_ran = (copy.init != nullptr && copy.init(&api) == 0);
      DeleteFileW(ini_path.c_str());
      // The changed byte back, so that only the plugin's own writes show below.
      if (cascade_case.changed_byte != 0) {
        *at(cascade_case.changed_byte) ^= 1;
      }
      bool sites_hold = true;
      for (size_t index = 0; index < CASCADE_LABELS.size(); ++index) {
        sites_hold = sites_hold && word_at(SITES[CASCADE_LABELS[index]].address) == cascade_case.cascades[index];
      }
      for (const SiteLabel label : {LABEL_SHADOW_SIZE_HIGH, LABEL_SHADOW_SIZE_MAX, LABEL_SHADOW_SIZE_MEDIUM}) {
        sites_hold = sites_hold
                     && std::memcmp(at(SITES[label].address), SITES[label].window.data() + SITE_MARGIN, SITES[label].length) == 0;
      }
      Expect(init_ran && ((copy.block->rows_applied & RowBit(ROW_SHADOW_MAP)) != 0) == cascade_case.row_in
                 && ((copy.block->rows_refused & RowBit(ROW_SHADOW_MAP)) == 0) == cascade_case.row_in && sites_hold
                 && Logged(cascade_case.line) && Logged("shadow cascades 2: patched") == (cascade_case.cascades == TWO_CASCADES),
             "cascades on the game file: the row, its seven sites' bytes and its line for the key");
    }
    SetEnvironmentVariableA(tweaks::ROUTE_VARIABLE, nullptr);
  }

  // The hand-over row on the game file. The first init above put its four sites in with no key (the switch on, the
  // lane waiting, no code line). Here each case is a copy's init on the file mapped again, with a ReShade.ini beside
  // this exe for the one init: the test key only adds the measuring; the install key 1 keeps the row's switch on (the
  // build's default holds its bit); one byte of the code the unit stands on changed before the init is the lane "code
  // differs" with the row's line.
  {
    const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
    const auto lane_of = [](const Plugin& copy) {
      return (copy.block->engine_status.load() >> ENGINE_HAND_OVER_SHIFT) & ENGINE_LANE_MASK;
    };
    const auto all_in = [&](const Plugin& copy) {
      return (copy.block->rows_applied & RowBit(ROW_HAND_OVER)) != 0
             && (copy.block->rows_refused & RowBit(ROW_HAND_OVER)) == 0
             && *at(SITES[LABEL_CHECK_ENTRY].address) == 0xe9 && *at(SITES[LABEL_TICK_ENTRY].address) == 0xe9
             && *at(SITES[LABEL_HANDOVER_POINT_1].address) == 0xe9
             && *at(SITES[LABEL_HANDOVER_POINT_2].address) == 0xe9
             && Logged("renodx_attila64: site CHECK_ENTRY 0xce75f0: applied")
             && Logged("renodx_attila64: site TICK_ENTRY 0xb99870: applied")
             && Logged("renodx_attila64: site HANDOVER_POINT_1 0x574c7f: applied")
             && Logged("renodx_attila64: site HANDOVER_POINT_2 0x574c8c: applied");
    };
    // `key` 1 for the one init (nullptr: no key); `changed`: an address whose byte is changed before it (0: none).
    const auto init_with = [&](const Plugin& copy, const wchar_t* key, uintptr_t changed) {
      if (key != nullptr) {
        WritePrivateProfileStringW(INI_SECTION, key, L"1", ini_path.c_str());
      }
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      if (changed != 0) {
        *at(changed) ^= 1;
      }
      const bool init_ran = (copy.init != nullptr && copy.init(&api) == 0);
      DeleteFileW(ini_path.c_str());
      return init_ran;
    };
    {
      const Plugin copy = copy_on_the_game_again(L"hand_over_measure");
      const bool init_ran = init_with(copy, INI_HAND_OVER_MEASURE, 0);
      Expect(init_ran && all_in(copy) && lane_of(copy) == ENGINE_NOT_USED_YET
                 && copy.block->core_wanted.load() == CORE_WANTED_DEFAULT
                 && Logged("renodx_attila64: hand-over: sites in (switch on, measure on)")
                 && !Logged("the battle core row is not in") && !Logged("hand-over: game code differs"),
             "hand-over on the game file: HandOverMeasure=1 only adds the measuring to the default");
      if (init_ran) {
        copy.game_started(&api);
        Expect(copy.block->rows_changed.load() == 0 && lane_of(copy) == ENGINE_NOT_USED_YET
                   && Logged("renodx_attila64: hand-over: task fetch 0x6e88f0: the game's bytes")
                   && !Logged("hand-over: game code differs"),
               "hand-over on the game file: the task fetch holds the bytes that were read, the code check holds again");
      }
    }
    {
      const Plugin copy = copy_on_the_game_again(L"hand_over_on");
      const bool init_ran = init_with(copy, ROW_INI_KEYS[ROW_HAND_OVER], 0);
      Expect(init_ran && all_in(copy) && lane_of(copy) == ENGINE_NOT_USED_YET
                 && (CORE_WANTED_DEFAULT & CORE_HAND_OVER_POINT) != 0
                 && copy.block->core_wanted.load() == CORE_WANTED_DEFAULT
                 && Logged("renodx_attila64: hand-over: sites in (switch on, measure off)")
                 && !Logged("hand-over: game code differs"),
             "hand-over on the game file: HandOver=1 keeps the switch on (the build's default holds it), the lane waits "
             "for the first hand-over");
    }
    {
      const Plugin copy = copy_on_the_game_again(L"hand_over_points");
      WritePrivateProfileStringW(INI_SECTION, INI_HAND_OVER_POINTS, L"2", ini_path.c_str());
      const bool init_ran = init_with(copy, ROW_INI_KEYS[ROW_HAND_OVER], 0);
      const auto key_lines = [] {
        const std::shared_lock lock(log_mutex);
        return std::ranges::count(log_lines, std::string("renodx_attila64: hand-over: test key HandOverPoints=2"));
      }();
      Expect(init_ran && all_in(copy) && lane_of(copy) == ENGINE_NOT_USED_YET
                 && copy.block->core_wanted.load()
                        == (CORE_WANTED_DEFAULT | CORE_HAND_OVER_POINT_2)
                 && Logged("renodx_attila64: hand-over: sites in (switch on, measure off)") && key_lines == 1
                 && !Logged("hand-over: game code differs"),
             "hand-over on the game file: HandOver=1 with HandOverPoints=2 sets both points' bits, the key's line "
             "once");
    }
    // One changed byte in each kind of range the row checks: the first and the last code range, and a table word.
    for (const auto& [folder, changed] :
         {std::pair<const wchar_t*, uintptr_t>{L"hand_over_first_range", hand_over::CODE_RANGES.front().address},
          std::pair<const wchar_t*, uintptr_t>{L"hand_over_last_range", hand_over::CODE_RANGES.back().address},
          std::pair<const wchar_t*, uintptr_t>{L"hand_over_table_word", hand_over::TABLE_WORDS.back().address}}) {
      const Plugin copy = copy_on_the_game_again(folder);
      const bool init_ran = init_with(copy, nullptr, changed);
      Expect(init_ran && all_in(copy) && lane_of(copy) == ENGINE_CODE_DIFFERS
                 && Logged("renodx_attila64: hand-over: game code differs (")
                 && Logged("renodx_attila64: hand-over: sites in (switch on, measure off)"),
             "hand-over on the game file: a changed byte of the code the unit stands on is the lane 'code differs', "
             "with the row's line; the sites stay in");
    }
  }

  // The unit copy row on the game file: with its value key 1 a copy's init and game start find both executes as read
  // and turn the copy on; the first init above (no key) says the game's copies run.
  {
    const Plugin copy = copy_on_the_game_again(L"unit_copy_on");
    const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_UNIT_COPY, L"1", ini_path.c_str());
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    const bool init_ran = (copy.init != nullptr && copy.init(&api) == 0);
    DeleteFileW(ini_path.c_str());
    if (init_ran) {
      copy.game_started(&api);
    }
    Expect(init_ran && Logged("renodx_attila64: site RIGID_WRITE_ENTRY 0x354cfe0: applied") && Logged(", unit copy on")
               && Logged("renodx_attila64: unit copy: on (soldiers and objects)") && !Logged("unit copy: game code differs")
               && copy.block->rows_changed.load() == 0,
           "unit copy on the game file: UnitCopy=1 is live after the game's start, both executes as read");
  }

  // The soldier runs row on the game file: on at the game's start, by default, with the parts of one shader set apart;
  // with the loader's patch in, together; and off with a byte of either loop, the submit function or the driver changed.
  {
    struct RunsCase {
      const wchar_t* folder;
      bool merged;
      uintptr_t changed;
      const char* line;
    };
    for (const RunsCase& runs :
         {RunsCase{L"soldier_runs_on", false, 0, "renodx_attila64: soldier runs: on (sets merge no), copies 0"},
          RunsCase{L"soldier_runs_merged", true, 0, "renodx_attila64: soldier runs: on (sets merge yes), copies 0"},
          RunsCase{L"soldier_runs_differs", false, 0x34ee6b5,
                   "renodx_attila64: soldier runs: game code differs (0x34ee290+0x50e)"}}) {
      const Plugin copy = copy_on_the_game_again(runs.folder);
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      const bool init_ran = (copy.init != nullptr && copy.init(&api) == 0);
      for (const auto& loop : soldier_runs::SET_PLACES) {
        for (const soldier_runs::CodePlace& place : loop) {
          if (runs.merged) {
            std::memset(at(place.address), 0x90, place.length);
          }
        }
      }
      if (runs.changed != 0) {
        *at(runs.changed) ^= 1;
      }
      if (init_ran) {
        copy.game_started(&api);
      }
      const auto lines = [] {
        const std::shared_lock lock(log_mutex);
        return std::ranges::count_if(
            log_lines, [](const std::string& line) { return line.starts_with("renodx_attila64: soldier runs: "); });
      }();
      // Where the copies are, from the line itself: both loops' first instructions, and eight functions of ours named.
      bool copies = runs.changed != 0;
      if (!copies) {
        const std::shared_lock lock(log_mutex);
        for (const std::string& line : log_lines) {
          if (!line.starts_with(runs.line)) continue;
          const std::string rest = line.substr(line.find("copies ") + 7);
          const auto* block = reinterpret_cast<const uint8_t*>(std::strtoull(rest.c_str(), nullptr, 16));
          copies = std::ranges::count(line, '+') == 1 + (8 * 2) && line.find("+0xd8d, code renodx_attila64 +0x") != std::string::npos
                   && std::memcmp(block, SITES[LABEL_SOLDIER_COLOUR_LOOP].window.data() + SITE_MARGIN, 16) == 0
                   && std::memcmp(block + 0x9c0, SITES[LABEL_SOLDIER_DEPTH_LOOP].window.data() + SITE_MARGIN, 16) == 0
                   && block[0x173] == (runs.merged ? 0x90 : 0x75);
        }
      }
      Expect(init_ran && Logged(runs.line) && lines == 1 && copies && copy.block->rows_changed.load() == 0
                 && Logged(", soldier runs on"),
             "soldier runs on the game file: the game's start says on, with how the loops treat a shader set, where the copies "
             "of the loops are and where our functions are, or names the code that differs");
    }
  }

  // The build check on the game file: one byte of the build id changed, and a copy's init refuses the game and
  // writes nothing (the first init above is the control: the same file accepted).
  {
    const Plugin copy = copy_on_the_game_again(L"wrong_build");
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    *at(BUILD_ID_NOTE_ADDRESS + 16) ^= 1;
    Expect(copy.init != nullptr && copy.init(&api) == 1 && copy.block->status.load() == STATUS_WRONG_GAME
               && Logged("renodx_attila64: not used: another game build")
               && std::ranges::all_of(SITES, [&](const Site& site) {
                    return std::memcmp(at(site.address), site.window.data() + SITE_MARGIN, site.length) == 0;
                  }),
           "the game file with another build id is refused, no site written");
    *at(BUILD_ID_NOTE_ADDRESS + 16) ^= 1;
  }

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
