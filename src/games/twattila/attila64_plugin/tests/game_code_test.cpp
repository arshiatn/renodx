/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game code row's stubs (game_code.hpp) against the game's own bytes. The harness maps the Linux build's load
// segments at their addresses, copies the game's float-to-half function (0x3009b90) and the sprite row's region of 20
// halves (0x32d9de5..0x32da007, its calls pointed at that copy) into code near the game as the references, and runs
// code through a thunk that loads every register, the flags and MXCSR from a state (rsp on a test stack) and captures
// them all where the code ends. Its own checks: a run of no code gives back its state, a state with one flag, MXCSR
// bit, register bit, xmm byte or memory byte changed is seen, each reference run twice gives the same state and memory
// (A/A), and each gives a known answer. A mapped image that is not the one the design read fails before any copied
// byte runs.
// The row, through copies of the built DLL (dll_cases\game_code_*, a ReShade.ini next to this exe for the keys): the
// DLL's own init places the sprite rows' stub and writes its site, with each refusal, the value key, the install key,
// code memory without write access and the re-check at game start.
// The sprite rows' stub as that init placed it, entered through its site, against the reference region, once per
// form this machine can run (SSE2, placed with the value key GameCodeAvx2 = 0; AVX2, with the test
// arm SpriteRowsAvx512Arm = 0 where the machine has AVX-512; and AVX-512, the keys' default where the CPU and Windows
// have it; a copy whose GetEnabledXStateFeatures import is a stand-in shows Windows' answer deciding):
// each word at its place, every class edge alone in every lane, random and edge frames under all 16 MXCSR modes with
// the whole memory and the registers the game keeps, rows and objects that end at a page without access, every overlap
// of the row, the frame and the objects, the game's whole loop of four rows, both factors of a product NaNs, the
// upper halves of ymm0-15 at both ways out, and (the long runs, skipped once a check above has failed) every 2^32
// value in all lanes at once and in each lane alone.
// The maths kernels, in the block the DLL's init placed and through the call sites it wrote, against each window's own
// x87 bytes: the sites' and the block's bytes, the Ziv leaf on made-up values around a float's midpoints, the state
// contract at every site by every way through a kernel (registers, flags, MXCSR, the x87 control word, top and tags,
// the memory around the slots and below rsp), the FP gate's states, the edge classes, 2^20 strided inputs a form, and
// the init's ways out (no room for the slots, a refused site, a site that cannot be put back). All inputs of a form
// are the check runs' (outside the repository), which need the CPU for minutes.
// The store-forward rewrites in place (STLF_ROWS): the rows' bytes against the generated table, each site run in the
// mapped image on the game's bytes and on ours (a pair's function from the site to its ret; a thunk whole, its call
// pointed at a stub) in 17 MXCSR states, where they may differ named exactly, and the install step's ways out.
// And the row's word in the DLL file as a batch tool looks for it.
// The scenery list sort (list_sort.hpp) as this test's own code: against std::stable_sort on random, repeated, ordered
// and edge keys, on six threads at once, and its ways to the game's own sort on recording fakes. Each of its wrong
// variants (SortByKey50<k>) must fail the test named for it: these controls run in every run. Then its windows
// through the DLL's init: the written bytes decoded and run in a bed with each window's own tail, the lists that go
// to the game's sort on fakes at each window's own two game functions, the keys, and the refusals by group.
// game_code_test.exe <renodx_attila64.dll> <game ELF> [-bench | -part <k>/<n> | -mutant <name>]; SKIPPED (exit 77,
// reported by build.ps1 as not run) without the ELF or when the game's range is taken. -part: the k-th of n runs that
// may go side by side, each from a folder of its own (the ini and the DLL's copies lie beside the exe): every other
// check, and of the long runs each n-th from the k-th on, counted in a line: the n parts together are the whole test,
// their long runs' counts add up to the number of all. -bench times instead of the long runs (2^20
// of their inputs only, no gate): the region against the sprite rows' stub a row. -mutant writes one wrong kernel of
// maths_mutants.h or of SORT_MUTANTS (or of the other call-only forms' tables: PB_ENT_MUTANTS, STLF_KERNEL_MUTANTS,
// SORT_ENTRY_MUTANTS, MULTIPLY_MUTANTS) over the placed block, or one of CELL_MUTANTS over the cell copy's written
// bytes, and ends after the kernels' and the cell copy's cases, which must then fail: the tests' own control, run by
// hand. One of SQRT_MUTANTS (a wrong reference, or wrong bytes at a square root site) ends after the square root
// sites' runs, which must then fail. One of STLF_MUTANTS (wrong bytes at a store-forward window) ends after those
// rows' state cases, which must then fail. One of sprite_mutants.h (wrong bytes over its form's placed sprite rows'
// stub) runs that form alone and ends after its runs, which must then fail.

#include <windows.h>

#include <emmintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <new>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../cpu_isa.hpp"
#include "../effect_calls.hpp"
#include "../game_code.hpp"
#include "../list_sort.hpp"
#include "../loader_api.h"
#include "../patcher.hpp"
#include "../perffix_module.hpp"
#include "../soldier_runs.hpp"
#include "../sound_guard.hpp"
#include "../trampoline.hpp"
#include "fake_loader.hpp"
#include "maths_mutants.h"
#include "sprite_mutants.h"

namespace {

using namespace twattila::attila64_plugin;
using namespace twattila::attila64_plugin::test;

// The half's function is its whole held range; the region runs from the sprite rows' site to that stub's way on.
inline constexpr const Site& HALF_SITE = SITES[LABEL_HALF_ENTRY];
inline constexpr const Site& ROWS_SITE = SITES[LABEL_SPRITE_ROWS];
inline constexpr const HeldRange& HALF_RANGE = *std::ranges::find(HELD_RANGES, LABEL_HALF_ENTRY, &HeldRange::label);
inline constexpr const HeldRange& ROWS_RANGE = *std::ranges::find(HELD_RANGES, LABEL_SPRITE_ROWS, &HeldRange::label);
inline constexpr uintptr_t HALF_ENTRY = HALF_RANGE.lo;
inline constexpr size_t HALF_BYTES = HALF_RANGE.hi - HALF_RANGE.lo;
inline constexpr uintptr_t ROWS_REGION = ROWS_SITE.address;
inline constexpr uintptr_t ROWS_REGION_END = SPRITE_ROWS_DONE;
inline constexpr size_t ROWS_CALLS = 20;
inline constexpr uint32_t GAME_CODE = RowBit(ROW_GAME_CODE);
// The row's refusal groups (sites.h Site::group: a group goes in whole or not at all), counted from the table.
inline constexpr auto GROUP_COUNT = static_cast<size_t>(std::ranges::count_if(SITES, [](const Site& site) {
  return site.row == ROW_GAME_CODE && site.group == site.label;
}));
// This table's groups are the sprite pair, the cell copy's three sites, each store-forward row with its check site, the
// element copy's four sites with theirs, each call site alone, each list sort window alone and each site whose stub has
// a key of its own alone (asserted below): a new site of the row that is none of those has to be argued about here.
inline constexpr auto KEYED_STUBS = static_cast<size_t>(
    std::ranges::count_if(game_code::STUBS[game_code::STUB_FORM_SSE2], [](const game_code::Stub& stub) {
      return stub.key != game_code::STUB_KEY_NONE;
    }));
static_assert(GROUP_COUNT == CALL_SITES.size() + 8 + list_sort::WINDOW_COUNT + KEYED_STUBS);
// The group cases' call site and the one behind it in the table: each a group of its own, each with held game code
// behind its own bytes. A byte of the first one's margin in front of it lies in no held range and in no other site's
// window, so only that site sees it.
inline constexpr size_t GROUP_CALL = 2;
inline constexpr const Site& GROUP_CALL_SITE = SITES[CALL_SITES[GROUP_CALL].label];
inline constexpr const Site& GROUP_CALL_NEXT = SITES[CALL_SITES[GROUP_CALL + 1].label];
inline constexpr const HeldRange& GROUP_CALL_RANGE =
    *std::ranges::find(HELD_RANGES, GROUP_CALL_SITE.label, &HeldRange::label);
inline constexpr const HeldRange& GROUP_CALL_NEXT_RANGE =
    *std::ranges::find(HELD_RANGES, GROUP_CALL_NEXT.label, &HeldRange::label);
inline constexpr uint32_t GROUP_CALL_MARGIN_BYTE = GROUP_CALL_SITE.address - (SITE_MARGIN / 2);
static_assert(std::ranges::all_of(CALL_SITES,
                                  [](const CallSite& call) { return SITES[call.label].group == call.label; })
              && GROUP_CALL_SITE.address + GROUP_CALL_SITE.length < GROUP_CALL_RANGE.hi
              && GROUP_CALL_NEXT.address + GROUP_CALL_NEXT.length < GROUP_CALL_NEXT_RANGE.hi
              && std::ranges::none_of(HELD_RANGES, [](const HeldRange& range) {
                   return range.lo <= GROUP_CALL_MARGIN_BYTE && GROUP_CALL_MARGIN_BYTE < range.hi;
                 })
              && std::ranges::none_of(SITES, [](const Site& site) {
                   return site.label != GROUP_CALL_SITE.label && site.address - SITE_MARGIN <= GROUP_CALL_MARGIN_BYTE
                          && GROUP_CALL_MARGIN_BYTE < site.address + site.length + SITE_MARGIN;
                 }));
// The one call site whose held range ends behind its own compare window: a changed last byte of the range is seen by
// the held hash alone.
inline constexpr const Site& HELD_ONLY_SITE = SITES[LABEL_SORT_RESULT_75A49E];
inline constexpr const HeldRange& HELD_ONLY_RANGE =
    *std::ranges::find(HELD_RANGES, LABEL_SORT_RESULT_75A49E, &HeldRange::label);
static_assert(HELD_ONLY_SITE.kind == SITE_CALL
              && HELD_ONLY_SITE.address + HELD_ONLY_SITE.length + SITE_MARGIN < HELD_ONLY_RANGE.hi);
// The cell copy's sites are one group: the two rewrites and the check site behind them.
static_assert(SITES[LABEL_CELL_COPY_3064CFB].group == SITES[LABEL_CELL_COPY_3064D08].group
              && SITES[LABEL_CELL_COPY_3064CFB].group == SITES[LABEL_CELL_JMP_3064D14].group
              && HALF_SITE.group == ROWS_SITE.group);
// The half's function as a caller calls it: only rax counts, and what the System V convention lets a callee change.
using HalfCall = uint32_t(ATTILA64_GAME_CALL*)(const uint32_t* value);

inline constexpr uint8_t RAX = 0;
inline constexpr uint8_t RCX = 1;
inline constexpr uint8_t RDX = 2;
inline constexpr uint8_t RSP = 4;
inline constexpr uint8_t RBP = 5;
inline constexpr uint8_t RSI = 6;
inline constexpr uint8_t RDI = 7;
inline constexpr uint8_t RBX = 3;
inline constexpr uint8_t R12 = 12;
inline constexpr uint8_t R13 = 13;
inline constexpr uint8_t R14 = 14;
inline constexpr uint8_t R15 = 15;
inline constexpr uint64_t FLAG_CF = 0x1;
inline constexpr uint32_t FLOAT_ONE = 0x3f800000;
inline constexpr uint16_t HALF_ONE = 0x3c00;
// CF PF AF ZF SF OF: the flags a test state may set (with IF and the reserved bit 1; DF stays clear, as the ABI wants).
inline constexpr uint64_t ARITHMETIC_FLAGS = 0x8d5;
inline constexpr uint32_t MXCSR_DEFAULT = 0x1f80;
inline constexpr uint32_t MXCSR_PRECISION = 0x20;

// Everything code under test can see or change in registers. The host fields are the thunk's own.
struct CpuState {
  std::array<uint64_t, 16> gpr = {};  // by register number: rax, rcx, rdx, rbx, rsp, rbp, rsi, rdi, r8-r15
  uint64_t flags = 0x202;
  uint32_t mxcsr = MXCSR_DEFAULT;
  uint32_t host_mxcsr = 0;
  uint64_t host_rsp = 0;
  std::array<std::array<uint8_t, 16>, 16> xmm = {};
};
static_assert(offsetof(CpuState, flags) == 0x80 && offsetof(CpuState, mxcsr) == 0x88
              && offsetof(CpuState, host_rsp) == 0x90 && offsetof(CpuState, xmm) == 0x98);
using Thunk = void(ATTILA64_GAME_CALL*)(const CpuState* in, CpuState* out);

// What a run's memory is: the test stack around rsp, a sprite row, and the two objects the region reads (r13, r15).
struct Arena {
  alignas(64) std::array<uint8_t, 0x600> bytes = {};
  bool operator==(const Arena&) const = default;
};
inline constexpr size_t ARENA_RSP = 0x200;    // 16-aligned: the region's movaps reads of [rsp + 0x10] and [rsp + 0x40]
inline constexpr size_t ARENA_ROW = 0x380;    // rbx: the region writes [rbx + 0x10, rbx + 0x38)
inline constexpr size_t ARENA_R13 = 0x400;    // [r13 + 0x1c, r13 + 0x44)
inline constexpr size_t ARENA_R15 = 0x480;    // [r15 + 0x60, r15 + 0x68)
inline constexpr size_t ARENA_INPUT = 0x500;  // the half's [rdi]

// The row's 20 words in the row's order, [rbx + 0x10 + 2 x lane]: where each one's float comes from. A product is
// [rsp + offset] x [rsp + second] in the game's operand order; both products share [rsp + 0x6c].
enum LaneBase : uint8_t { BASE_RSP, BASE_R13, BASE_R15, BASE_PRODUCT, BASE_ZERO };
struct Lane {
  LaneBase base = BASE_RSP;
  uint8_t offset = 0;
  uint8_t second = 0;
};
inline constexpr size_t ROW_WORDS = 20;
inline constexpr size_t ROW_WORDS_OFFSET = 0x10;
inline constexpr uint8_t SHARED_FACTOR = 0x6c;
inline constexpr std::array<Lane, ROW_WORDS> LANES = {{
    {BASE_RSP, 0x38}, {BASE_RSP, 0x34}, {BASE_R13, 0x1c}, {BASE_RSP, 0x08},
    {BASE_RSP, 0x68}, {BASE_RSP, 0x64}, {BASE_PRODUCT, 0x30, SHARED_FACTOR}, {BASE_R13, 0x40},
    {BASE_PRODUCT, SHARED_FACTOR, 0x2c}, {BASE_RSP, 0x10}, {BASE_ZERO}, {BASE_RSP, 0x40},
    {BASE_R13, 0x28}, {BASE_R13, 0x2c}, {BASE_R13, 0x30}, {BASE_R13, 0x34},
    {BASE_R13, 0x38}, {BASE_R13, 0x3c}, {BASE_R15, 0x60}, {BASE_R15, 0x64},
}};
// One row for the bench's runner: the four registers the region reads through.
struct RowPointers {
  uint64_t rsp = 0;
  uint64_t rbx = 0;
  uint64_t r13 = 0;
  uint64_t r15 = 0;
};
using RowsRunner = void(ATTILA64_GAME_CALL*)(const RowPointers* rows);
// The sprite rows' stub by form: a form's name in this test's lines, and its words in the DLL's stubs line.
inline constexpr std::array<const char*, game_code::STUB_FORM_COUNT> STUB_FORM_WORDS = {"SSE2", "AVX2", "AVX-512"};
inline constexpr std::array<const char*, game_code::STUB_FORM_COUNT> ROWS_STUB_WORDS = {"sprite rows 0x51b",
                                                                                        "sprite rows avx2 0x2c8",
                                                                                        "sprite rows avx512 0x2d8"};
// The stubs line prints each stub's size: a stub that changes size fails here, not only in that line's check.
static_assert(game_code::SPRITE_ROWS.size() == 0x51b && game_code::SPRITE_ROWS_AVX2.size() == 0x2c8
              && game_code::SPRITE_ROWS_AVX512.size() == 0x2d8);
// The sprite rows' stub is the row's first placed stub, and its block the SSE2 stub's on whole cache lines: the AVX2
// and AVX-512 forms moved nothing in the code near the game. Each stub with a key of its own takes one line behind it,
// but the soldier walk's and the part copy's (draw_walk_test.cpp has their cases), which take five and four, and the
// barricade search's and the three early fetches' (battle_wait_test.cpp): two, five, three and two.
static_assert(game_code::LAYOUT.offsets[LABEL_SPRITE_ROWS] == 0
              && game_code::LAYOUT.bytes
                     == ((game_code::SPRITE_ROWS.size() + game_code::BLOCK_ALIGNMENT - 1)
                         & ~(game_code::BLOCK_ALIGNMENT - 1))
                            + ((KEYED_STUBS - 6 + 5 + 4 + 2 + 5 + 3 + 2) * game_code::BLOCK_ALIGNMENT));
// The upper halves of ymm0-15, which CpuState does not carry.
using YmmUppers = std::array<std::array<uint8_t, 16>, 16>;
// zmm16-31 whole, which neither CpuState nor YmmUppers carries: loaded from and stored to memory around a run of the
// AVX-512 stub (C-Z). Functions of their own because the instructions need the target attribute; called only where
// the CPU and Windows have AVX-512. Nothing of the test between a load and a store is built for AVX-512, so only the
// code under test can change these registers.
using ZmmHigh = std::array<std::array<uint8_t, 64>, 16>;
__attribute__((target("avx512f"))) void LoadZmmHigh(const ZmmHigh& values) {
  __asm__ volatile(
      "vmovdqu64 0x000(%0), %%zmm16\n\t"
      "vmovdqu64 0x040(%0), %%zmm17\n\t"
      "vmovdqu64 0x080(%0), %%zmm18\n\t"
      "vmovdqu64 0x0c0(%0), %%zmm19\n\t"
      "vmovdqu64 0x100(%0), %%zmm20\n\t"
      "vmovdqu64 0x140(%0), %%zmm21\n\t"
      "vmovdqu64 0x180(%0), %%zmm22\n\t"
      "vmovdqu64 0x1c0(%0), %%zmm23\n\t"
      "vmovdqu64 0x200(%0), %%zmm24\n\t"
      "vmovdqu64 0x240(%0), %%zmm25\n\t"
      "vmovdqu64 0x280(%0), %%zmm26\n\t"
      "vmovdqu64 0x2c0(%0), %%zmm27\n\t"
      "vmovdqu64 0x300(%0), %%zmm28\n\t"
      "vmovdqu64 0x340(%0), %%zmm29\n\t"
      "vmovdqu64 0x380(%0), %%zmm30\n\t"
      "vmovdqu64 0x3c0(%0), %%zmm31"
      :
      : "r"(values.data()), "m"(values)
      : "zmm16", "zmm17", "zmm18", "zmm19", "zmm20", "zmm21", "zmm22", "zmm23",
        "zmm24", "zmm25", "zmm26", "zmm27", "zmm28", "zmm29", "zmm30", "zmm31");
}
__attribute__((target("avx512f"))) void StoreZmmHigh(ZmmHigh* values) {
  __asm__ volatile(
      "vmovdqu64 %%zmm16, 0x000(%0)\n\t"
      "vmovdqu64 %%zmm17, 0x040(%0)\n\t"
      "vmovdqu64 %%zmm18, 0x080(%0)\n\t"
      "vmovdqu64 %%zmm19, 0x0c0(%0)\n\t"
      "vmovdqu64 %%zmm20, 0x100(%0)\n\t"
      "vmovdqu64 %%zmm21, 0x140(%0)\n\t"
      "vmovdqu64 %%zmm22, 0x180(%0)\n\t"
      "vmovdqu64 %%zmm23, 0x1c0(%0)\n\t"
      "vmovdqu64 %%zmm24, 0x200(%0)\n\t"
      "vmovdqu64 %%zmm25, 0x240(%0)\n\t"
      "vmovdqu64 %%zmm26, 0x280(%0)\n\t"
      "vmovdqu64 %%zmm27, 0x2c0(%0)\n\t"
      "vmovdqu64 %%zmm28, 0x300(%0)\n\t"
      "vmovdqu64 %%zmm29, 0x340(%0)\n\t"
      "vmovdqu64 %%zmm30, 0x380(%0)\n\t"
      "vmovdqu64 %%zmm31, 0x3c0(%0)"
      :
      : "r"(values->data())
      : "memory");
}
// The sprite rows' site replaced one instruction; the game's next one, where the stub's second way out goes on.
inline constexpr std::array<uint8_t, 9> ROWS_SCRATCH_STORE = {0xf3, 0x0f, 0x11, 0x84, 0x24, 0x94, 0x00, 0x00, 0x00};
// The game's loop around the region: from its counter's reset to the function's epilogue.
inline constexpr uintptr_t ROWS_LOOP = 0x32d9d3e;
inline constexpr uintptr_t ROWS_LOOP_END = 0x32da020;
inline constexpr size_t ZERO_LANE = std::ranges::find(LANES, BASE_ZERO, &Lane::base) - LANES.begin();
// a = a float's bits without the sign: the game's function has a path of its own for [DENORMAL_HALF_FIRST,
// NORMAL_HALF_FIRST), the halves below the smallest normal one.
inline constexpr uint32_t DENORMAL_HALF_FIRST = 0x33800000;
inline constexpr uint32_t NORMAL_HALF_FIRST = 0x38800000;
// Both neighbours of every class's first and last value, of the rounding's ties, and of the float's own classes.
inline constexpr std::array<uint32_t, 32> CLASS_EDGES = {
    0x00000000, 0x00000001, 0x007fffff, 0x00800000, 0x33000400, 0x33000401, 0x337fffff, 0x33800000,
    0x33800001, 0x387fffff, 0x38800000, 0x38800001, 0x38801000, 0x38801001, 0x3f800000, 0x3f800fff,
    0x3f801000, 0x3f801001, 0x3f802fff, 0x3f803000, 0x3f803001, 0x477fefff, 0x477ff000, 0x477fffff,
    0x47800000, 0x47800001, 0x7f7fffff, 0x7f800000, 0x7f800001, 0x7fbfffff, 0x7fc00000, 0x7fffffff,
};
// A row's memory of its own for the long runs and the bench: the frame, the row and the two objects, apart.
struct LightRow {
  alignas(64) std::array<uint8_t, 0x200> bytes = {};
};
inline constexpr size_t LIGHT_RSP = 0x40;   // [0x38, 0xd8)
inline constexpr size_t LIGHT_ROW = 0x100;  // [0x110, 0x138)
inline constexpr size_t LIGHT_R13 = 0x140;  // [0x15c, 0x184)
inline constexpr size_t LIGHT_R15 = 0x190;  // [0x1f0, 0x1f8)

// The page-edge runs: an access violation while one is expected goes on at the thunk's way back (rax = the run's out
// state, rsp the host's from it). Code near the game has no unwind data and rsp is on a test stack, so a frame-based
// handler would never be found.
DWORD fault_out_slot = 0;
uintptr_t fault_resume = 0;
thread_local bool fault_expected = false;
thread_local bool fault_seen = false;
LONG CALLBACK ResumeAfterFault(EXCEPTION_POINTERS* info) {
  if (!fault_expected || info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  fault_expected = false;
  fault_seen = true;
  const auto* out = static_cast<const CpuState*>(TlsGetValue(fault_out_slot));
  info->ContextRecord->Rax = reinterpret_cast<DWORD64>(out);
  info->ContextRecord->Rsp = out->host_rsp;
  info->ContextRecord->Rip = fault_resume;
  return EXCEPTION_CONTINUE_EXECUTION;
}

// The store-forward thunks' runs: any exception while a copy runs, at any address, ends that copy at the thunk's way
// back and is kept for the case to judge (its code, its address, MXCSR in the faulting context), so a wrong rewrite
// that jumps away or stops on an int3 fails its case by name instead of ending the test.
thread_local bool trap_armed = false;
thread_local DWORD trap_code = 0;
thread_local uintptr_t trap_address = 0;
thread_local uint32_t trap_mxcsr = 0;
LONG CALLBACK TrapAnyException(EXCEPTION_POINTERS* info) {
  if (!trap_armed) return EXCEPTION_CONTINUE_SEARCH;
  trap_armed = false;
  trap_code = info->ExceptionRecord->ExceptionCode;
  trap_address = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
  trap_mxcsr = info->ContextRecord->MxCsr;
  const auto* out = static_cast<const CpuState*>(TlsGetValue(fault_out_slot));
  info->ContextRecord->Rax = reinterpret_cast<DWORD64>(out);
  info->ContextRecord->Rsp = out->host_rsp;
  info->ContextRecord->Rip = fault_resume;
  return EXCEPTION_CONTINUE_EXECUTION;
}

// Wrong sort result kernels, for this test's own control (-mutant <name>): bytes over the placed block, as
// maths_mutants.h's. The sort result's state cases must fail on each.
inline constexpr std::array<MathsMutant, 3> SORT_MUTANTS = {{
    // The second load at [rsp + 0x30] again: both floats the first.
    {.name = "M-1544a", .offset = game_code::SORT_RESULT_ENTRY + 11, .size = 1, .bytes = {0x30}, .original = {0x34}},
    // movlhps xmm2, xmm1 for unpcklps: the second float two dwords higher.
    {.name = "M-1544b",
     .offset = game_code::SORT_RESULT_ENTRY + 12,
     .size = 3,
     .bytes = {0x0f, 0x16, 0xd1},
     .original = {0x0f, 0x14, 0xd1}},
    // xmm3 as the kernel's second register: a register the game's code behind the site does not write.
    {.name = "M-1544c",
     .offset = game_code::SORT_RESULT_ENTRY + 6,
     .size = 9,
     .bytes = {0xf3, 0x0f, 0x10, 0x5c, 0x24, 0x34, 0x0f, 0x14, 0xd3},
     .original = {0xf3, 0x0f, 0x10, 0x4c, 0x24, 0x34, 0x0f, 0x14, 0xd1}},
}};
// Wrong entry copy kernels (pb_ent), the same way. The entry copy's whole-function runs must fail on each.
inline constexpr std::array<MathsMutant, 2> PB_ENT_MUTANTS = {{
    // The two pinsrw lanes swapped: the word at 0x10 lands in word 1, the padding word in word 0.
    {.name = "M-PBh",
     .offset = game_code::PB_ENT_ENTRY + 0x0b,
     .size = 14,
     .bytes = {0x66, 0x41, 0x0f, 0xc4, 0x46, 0x10, 0x01, 0x66, 0x41, 0x0f, 0xc4, 0x46, 0x12, 0x00},
     .original = {0x66, 0x41, 0x0f, 0xc4, 0x46, 0x10, 0x00, 0x66, 0x41, 0x0f, 0xc4, 0x46, 0x12, 0x01}},
    // movlps for the first movhps: the qword at 0x18 lands in xmm0's low half.
    {.name = "M-PBi",
     .offset = game_code::PB_ENT_ENTRY + 0x19,
     .size = 5,
     .bytes = {0x41, 0x0f, 0x12, 0x46, 0x18},
     .original = {0x41, 0x0f, 0x16, 0x46, 0x18}},
}};
// Each mutant's `original` is what the kernels' source holds at its offset, so the run-time check of the placed block
// passes on the block as built and a mutant fails on its own cases, not on that check.
static_assert(std::ranges::all_of(MATHS_MUTANTS, [](const MathsMutant& mutant) {
  return std::equal(mutant.original.begin(), mutant.original.begin() + mutant.size,
                    game_code::MATHS_KERNELS.begin() + mutant.offset);
}), "each maths mutant's original is the maths kernels' bytes at its offset");
static_assert(std::ranges::all_of(SPRITE_MUTANTS, [](const SpriteMutant& mutant) {
  return std::equal(mutant.original.begin(), mutant.original.begin() + mutant.size,
                    game_code::STUBS[mutant.form][LABEL_SPRITE_ROWS].code.begin() + mutant.offset);
}), "each sprite mutant's original is its form's sprite rows' stub at its offset");
// The AVX-512 stub is the one the offline bench timed and its static checks read (registers 0-15 and k1-k7 only, no
// zmm, the reads and writes, vzeroupper on both ways out): the SHA-256 (FIPS 180-4) of its bytes as game_code.hpp
// holds them, the two jumps' rel32 zero, is that candidate's.
static_assert([] {
  constexpr std::array<uint32_t, 64> ROUND_CONSTANTS = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
      0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
      0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
      0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
      0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
      0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
      0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  std::array<uint32_t, 8> hash = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                  0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  // The message, a 0x80 byte, zeros, and the message's bit count as 8 big-endian bytes, in blocks of 64.
  const size_t size = game_code::SPRITE_ROWS_AVX512.size();
  const size_t padded = ((size + 9 + 63) / 64) * 64;
  for (size_t block = 0; block < padded; block += 64) {
    std::array<uint32_t, 64> words = {};
    for (size_t index = 0; index < 64; ++index) {
      const size_t place = block + index;
      uint8_t byte = 0;
      if (place < size) {
        byte = game_code::SPRITE_ROWS_AVX512[place];
      } else if (place == size) {
        byte = 0x80;
      } else if (place >= padded - 8) {
        byte = static_cast<uint8_t>((uint64_t{size} * 8) >> ((padded - 1 - place) * 8));
      }
      words[index / 4] |= uint32_t{byte} << (24 - (8 * (index % 4)));
    }
    for (size_t index = 16; index < 64; ++index) {
      const uint32_t before_15 = words[index - 15];
      const uint32_t before_2 = words[index - 2];
      words[index] = words[index - 16] + (std::rotr(before_15, 7) ^ std::rotr(before_15, 18) ^ (before_15 >> 3))
                     + words[index - 7] + (std::rotr(before_2, 17) ^ std::rotr(before_2, 19) ^ (before_2 >> 10));
    }
    std::array<uint32_t, 8> state = hash;  // a, b, c, d, e, f, g, h
    for (size_t round = 0; round < 64; ++round) {
      const uint32_t first = state[7] + (std::rotr(state[4], 6) ^ std::rotr(state[4], 11) ^ std::rotr(state[4], 25))
                             + ((state[4] & state[5]) ^ (~state[4] & state[6])) + ROUND_CONSTANTS[round] + words[round];
      const uint32_t second = (std::rotr(state[0], 2) ^ std::rotr(state[0], 13) ^ std::rotr(state[0], 22))
                              + ((state[0] & state[1]) ^ (state[0] & state[2]) ^ (state[1] & state[2]));
      state = {first + second, state[0], state[1], state[2], state[3] + first, state[4], state[5], state[6]};
    }
    for (size_t index = 0; index < hash.size(); ++index) {
      hash[index] += state[index];
    }
  }
  return hash == std::array<uint32_t, 8>{0xc91107c1, 0x0bc46ec4, 0x06d29539, 0xc92b8b9e,
                                         0xfec6cabf, 0x4d226a3e, 0xc133cb6c, 0x340c8e57};
}(), "the AVX-512 sprite rows' stub is the timed candidate, byte for byte (sha256 c91107c1...)");
static_assert(std::ranges::all_of(SORT_MUTANTS, [](const MathsMutant& mutant) {
  return std::equal(mutant.original.begin(), mutant.original.begin() + mutant.size,
                    game_code::SORT_RESULT_KERNEL.begin() + (mutant.offset - game_code::SORT_RESULT_ENTRY));
}), "each sort mutant's original is the sort result kernel's bytes at its offset");
static_assert(std::ranges::all_of(PB_ENT_MUTANTS, [](const MathsMutant& mutant) {
  return std::equal(mutant.original.begin(), mutant.original.begin() + mutant.size,
                    game_code::PB_ENT_KERNEL.begin() + (mutant.offset - game_code::PB_ENT_ENTRY));
}), "each entry copy mutant's original is the entry copy kernel's bytes at its offset");
// Wrong list append kernels (pb_u16, pb_ptr), the same way. The list appends' cases must fail on each, in the case
// its line names.
inline constexpr std::array<MathsMutant, 8> PB_MUTANTS = {{
    // ja for jae: a full list (size = capacity) takes the append instead of the game's grow path.
    {.name = "M-PBa", .offset = game_code::PB_U16_ENTRY + 0x07, .size = 1, .bytes = {0x77}, .original = {0x73}},
    // No dec ecx (a 2-byte nop): rcx leaves as the size + 1.
    {.name = "M-PBb", .offset = game_code::PB_U16_ENTRY + 0x1e, .size = 2, .bytes = {0x66, 0x90}, .original = {0xff, 0xc9}},
    // The size stored before the element: je +0x1d; inc dword ptr [rdi + 4]; mov dx, [rsi]; mov [rax], dx; ret;
    // inc dword ptr [rdi + 4] (then the kernel's ret). The same registers and, apart, the same memory.
    {.name = "M-PBc",
     .offset = game_code::PB_U16_ENTRY + 0x11,
     .size = 15,
     .bytes = {0x74, 0x0a, 0xff, 0x47, 0x04, 0x66, 0x8b, 0x16, 0x66, 0x89, 0x10, 0xc3, 0xff, 0x47, 0x04},
     .original = {0x74, 0x06, 0x66, 0x8b, 0x16, 0x66, 0x89, 0x10, 0xff, 0xc1, 0x89, 0x4f, 0x04, 0xff, 0xc9}},
    // lea eax, [rax + 2]: the size two more.
    {.name = "M-PBd", .offset = game_code::PB_PTR_ENTRY + 0x1a, .size = 1, .bytes = {0x02}, .original = {0x01}},
    // add eax, 1 for the lea: the same registers and memory, other flags.
    {.name = "M-PBe",
     .offset = game_code::PB_PTR_ENTRY + 0x18,
     .size = 3,
     .bytes = {0x83, 0xc0, 0x01},
     .original = {0x8d, 0x40, 0x01}},
    // The full list's pushes with r14 before r15.
    {.name = "M-PBf",
     .offset = game_code::PB_U16_ENTRY + 0x21,
     .size = 4,
     .bytes = {0x41, 0x56, 0x41, 0x57},
     .original = {0x41, 0x57, 0x41, 0x56}},
    // The jump back one byte early, into the game's third push.
    {.name = "M-PBg", .offset = game_code::PB_U16_ENTRY + 0x2d, .size = 1, .bytes = {0x55}, .original = {0x56}},
    // The full list's third push left out (a 2-byte nop).
    {.name = "M-PBo", .offset = game_code::PB_U16_ENTRY + 0x25, .size = 2, .bytes = {0x66, 0x90}, .original = {0x41, 0x54}},
}};
static_assert(std::ranges::all_of(PB_MUTANTS, [](const MathsMutant& mutant) {
  return std::equal(mutant.original.begin(), mutant.original.begin() + mutant.size,
                    game_code::KERNEL_BLOCK_PLAIN.begin() + mutant.offset)
         && mutant.offset >= game_code::PB_U16_ENTRY;
}), "each list append mutant's original is its kernel's bytes at its offset");
// Wrong 16-byte copy kernels (stlf_34f37f6), the same way. The 16-byte copy's state cases must fail on each.
inline constexpr std::array<MathsMutant, 3> STLF_KERNEL_MUTANTS = {{
    // The first pinsrw into word 1: the word at 4 lands in the first dword's upper half.
    {.name = "Ba", .offset = game_code::STLF_34F37F6_ENTRY + 0x0b, .size = 1, .bytes = {0x01}, .original = {0x02}},
    // movlps for the movhps: the qword at 8 lands in xmm0's low half.
    {.name = "Bb", .offset = game_code::STLF_34F37F6_ENTRY + 0x15, .size = 1, .bytes = {0x12}, .original = {0x16}},
    // The second pinsrw into word 2 again: the word at 6 lands where the word at 4 belongs.
    {.name = "Bc", .offset = game_code::STLF_34F37F6_ENTRY + 0x12, .size = 1, .bytes = {0x02}, .original = {0x03}},
}};
static_assert(std::ranges::all_of(STLF_KERNEL_MUTANTS, [](const MathsMutant& mutant) {
  return std::equal(mutant.original.begin(), mutant.original.begin() + mutant.size,
                    game_code::STLF_34F37F6_KERNEL.begin() + (mutant.offset - game_code::STLF_34F37F6_ENTRY));
}), "each 16-byte copy mutant's original is its kernel's bytes at its offset");
// A wrong sort entry kernel (sort_entry), the same way. The sort entry's state cases must fail on it.
inline constexpr std::array<MathsMutant, 1> SORT_ENTRY_MUTANTS = {{
    // mov r12, [rbx + 8]; mov rax, [r15]; ret: the first entity from the slot behind its own, and no prefetch.
    {.name = "M-48d",
     .offset = game_code::SORT_ENTRY_ENTRY,
     .size = 8,
     .bytes = {0x4c, 0x8b, 0x63, 0x08, 0x49, 0x8b, 0x07, 0xc3},
     .original = {0x4c, 0x8b, 0x23, 0x49, 0x8b, 0x07, 0x41, 0x0f}},
}};
static_assert(std::ranges::all_of(SORT_ENTRY_MUTANTS, [](const MathsMutant& mutant) {
  return std::equal(mutant.original.begin(), mutant.original.begin() + mutant.size,
                    game_code::SORT_ENTRY_KERNEL.begin() + (mutant.offset - game_code::SORT_ENTRY_ENTRY));
}), "each sort entry mutant's original is its kernel's bytes at its offset");
// Wrong line-of-sight multiply kernels (stlf_dcd0eb, stlf_dcd785, stlf_dcd83e): a whole kernel, written over its own
// in the placed block. Its form's state cases must fail on each.
struct MultiplyMutant {
  const char* name = nullptr;
  MathsForm form = FORM_COUNT;
  uint8_t size = 0;
  std::array<uint8_t, 64> bytes = {};
};
inline constexpr std::array<MultiplyMutant, 3> MULTIPLY_MUTANTS = {{
    // mulps xmm1, xmm0; movaps xmm0, xmm1 for the mulps: of two NaNs the operand's, not xmm0's.
    {.name = "Ha",
     .form = FORM_STLF_DCD0EB,
     .size = 42,
     .bytes = {0xf3, 0x0f, 0x10, 0x4c, 0x24, 0x58, 0x66, 0x0f, 0x3a, 0x21, 0x4c, 0x24, 0x5c, 0x10,
               0x66, 0x0f, 0x3a, 0x21, 0x4c, 0x24, 0x60, 0x20, 0x66, 0x0f, 0x3a, 0x21, 0x4c, 0x24,
               0x64, 0x30, 0x0f, 0x59, 0xc8, 0x0f, 0x28, 0xc1, 0x0f, 0x29, 0x44, 0x24, 0x58, 0xc3}},
    // An 11-byte nop for the last insertps: the operand's lane 3 is zero.
    {.name = "Hb",
     .form = FORM_STLF_DCD785,
     .size = 54,
     .bytes = {0xf3, 0x0f, 0x10, 0x8c, 0x24, 0xa8, 0x00, 0x00, 0x00, 0x66, 0x0f, 0x3a, 0x21, 0x8c,
               0x24, 0xac, 0x00, 0x00, 0x00, 0x10, 0x66, 0x0f, 0x3a, 0x21, 0x8c, 0x24, 0xb0, 0x00,
               0x00, 0x00, 0x20, 0x66, 0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00,
               0x0f, 0x59, 0xc1, 0x0f, 0x29, 0x84, 0x24, 0xa8, 0x00, 0x00, 0x00, 0xc3}},
    // xmm1 as the kernel's register: a register the game's code behind the site may read.
    {.name = "Hc",
     .form = FORM_STLF_DCD83E,
     .size = 54,
     .bytes = {0xf3, 0x0f, 0x10, 0x8c, 0x24, 0x98, 0x00, 0x00, 0x00, 0x66, 0x0f, 0x3a, 0x21, 0x8c,
               0x24, 0x9c, 0x00, 0x00, 0x00, 0x10, 0x66, 0x0f, 0x3a, 0x21, 0x8c, 0x24, 0xa0, 0x00,
               0x00, 0x00, 0x20, 0x66, 0x0f, 0x3a, 0x21, 0x8c, 0x24, 0xa4, 0x00, 0x00, 0x00, 0x30,
               0x0f, 0x59, 0xc1, 0x0f, 0x29, 0x84, 0x24, 0x98, 0x00, 0x00, 0x00, 0xc3}},
}};
static_assert(std::ranges::all_of(MULTIPLY_MUTANTS, [](const MultiplyMutant& mutant) {
  return game_code::MATHS_ENTRIES[mutant.form] + mutant.size
         <= ((mutant.form + 1 < FORM_COUNT) ? size_t{game_code::MATHS_ENTRIES[mutant.form + 1]}
                                            : game_code::KERNEL_BLOCK_BYTES);
}), "each multiply mutant ends in front of the next kernel, or at the block's end");

// Wrong rewrites of the cell copy, for this test's own control (-mutant <name>): bytes over one of its two sites as
// the plugin writes it. The cell copy's cases must fail on each. `original` is what the plugin's rewrite holds there,
// checked before the write (a rewrite that changed must not take a mutant somewhere else).
struct CellMutant {
  const char* name = nullptr;
  SiteLabel label = LABEL_COUNT;
  uint8_t offset = 0;
  uint8_t size = 0;
  std::array<uint8_t, 3> bytes = {};
  std::array<uint8_t, 3> original = {};
};
inline constexpr std::array<CellMutant, 4> CELL_MUTANTS = {{
    // The first site's je a jne: the copy is skipped.
    {.name = "M-1545a",
     .label = LABEL_CELL_COPY_3064CFB,
     .offset = 9,
     .size = 1,
     .bytes = {0x75},
     .original = {0x74}},
    // The second store to [rax] again: the cell's high dword is lost.
    {.name = "M-1545b",
     .label = LABEL_CELL_COPY_3064D08,
     .offset = 9,
     .size = 3,
     .bytes = {0x89, 0x08, 0x90},
     .original = {0x89, 0x48, 0x04}},
    // imul by 4: another element.
    {.name = "M-1545c",
     .label = LABEL_CELL_COPY_3064CFB,
     .offset = 3,
     .size = 1,
     .bytes = {0x04},
     .original = {0x08}},
    // The first site's je a 2-byte nop: no null check, the store goes to address 0.
    {.name = "M-1545d",
     .label = LABEL_CELL_COPY_3064CFB,
     .offset = 9,
     .size = 2,
     .bytes = {0x66, 0x90},
     .original = {0x74, 0x0e}},
}};
// As for the kernels' mutants: each `original` is what the table's rewrite holds at its offset.
static_assert(std::ranges::all_of(CELL_MUTANTS, [](const CellMutant& mutant) {
  const CodePatch& patch = *std::ranges::find(CODE_PATCHES, mutant.label, &CodePatch::label);
  return std::equal(mutant.original.begin(), mutant.original.begin() + mutant.size,
                    patch.bytes.begin() + mutant.offset);
}), "each cell mutant's original is its site's rewrite (sites.h CODE_PATCHES) at its offset");

// The store-forward rewrites in place as they were designed: a pair row (the two movss stores of a float pair at the
// end of a function its callers reload as 8 bytes: unpcklps and one 8-byte store) or a thunk row (a store and reload
// in front of `pop rax; ret`: movaps, lea rsp, ret), and the check site right behind each.
struct StlfRow {
  SiteLabel label = LABEL_COUNT;
  SiteLabel closer = LABEL_COUNT;
  uint32_t address = 0;
  uint8_t length = 0;
  std::array<uint8_t, 12> game = {};
  std::array<uint8_t, 12> ours = {};
  uint8_t closer_length = 0;
  std::array<uint8_t, 5> closer_game = {};
  // A pair row: the xmm numbers of unpcklps's destination and source. A thunk row: its float's place in the block.
  uint8_t pair_first = 0;
  uint8_t pair_second = 0;
  uint8_t thunk_float = 0;
};
inline constexpr std::array<uint8_t, 12> THUNK_GAME = {0xf3, 0x0f, 0x11, 0x4c, 0x24, 0x04,   // movss [rsp + 4], xmm1
                                                       0xf3, 0x0f, 0x10, 0x44, 0x24, 0x04};  // movss xmm0, [rsp + 4]
// movaps xmm0, xmm1; lea rsp, [rsp + 8]; ret; int3 x 3
inline constexpr std::array<uint8_t, 12> THUNK_OURS = {0x0f, 0x28, 0xc1, 0x48, 0x8d, 0x64,
                                                       0x24, 0x08, 0xc3, 0xcc, 0xcc, 0xcc};
inline constexpr std::array<StlfRow, 5> STLF_ROWS = {{
    // movss [rdi], xmm3; movss [rdi + 4], xmm4 -> unpcklps xmm3, xmm4; movq [rdi], xmm3; nop. Behind: mov rax, rdi; ret
    {.label = LABEL_STLF_3004F8B,
     .closer = LABEL_STLF_END_3004F94,
     .address = 0x3004f8b,
     .length = 9,
     .game = {0xf3, 0x0f, 0x11, 0x1f, 0xf3, 0x0f, 0x11, 0x67, 0x04},
     .ours = {0x0f, 0x14, 0xdc, 0x66, 0x0f, 0xd6, 0x1f, 0x66, 0x90},
     .closer_length = 4,
     .closer_game = {0x48, 0x89, 0xf8, 0xc3},
     .pair_first = 3,
     .pair_second = 4},
    // The same with xmm0 and xmm1.
    {.label = LABEL_STLF_3020033,
     .closer = LABEL_STLF_END_302003C,
     .address = 0x3020033,
     .length = 9,
     .game = {0xf3, 0x0f, 0x11, 0x07, 0xf3, 0x0f, 0x11, 0x4f, 0x04},
     .ours = {0x0f, 0x14, 0xc1, 0x66, 0x0f, 0xd6, 0x07, 0x66, 0x90},
     .closer_length = 4,
     .closer_game = {0x48, 0x89, 0xf8, 0xc3},
     .pair_first = 0,
     .pair_second = 1},
    // The same with xmm1 and xmm2. Behind: movss [rdi + 8], xmm3
    {.label = LABEL_STLF_AC356A,
     .closer = LABEL_STLF_END_AC3573,
     .address = 0xac356a,
     .length = 9,
     .game = {0xf3, 0x0f, 0x11, 0x0f, 0xf3, 0x0f, 0x11, 0x57, 0x04},
     .ours = {0x0f, 0x14, 0xca, 0x66, 0x0f, 0xd6, 0x0f, 0x66, 0x90},
     .closer_length = 5,
     .closer_game = {0xf3, 0x0f, 0x11, 0x5f, 0x08},
     .pair_first = 1,
     .pair_second = 2},
    // The two thunks. Behind each: pop rax; ret, where its early exit lands.
    {.label = LABEL_STLF_7825E5,
     .closer = LABEL_STLF_END_7825F1,
     .address = 0x7825e5,
     .length = 12,
     .game = THUNK_GAME,
     .ours = THUNK_OURS,
     .closer_length = 2,
     .closer_game = {0x58, 0xc3},
     .thunk_float = 0x1c},
    {.label = LABEL_STLF_782685,
     .closer = LABEL_STLF_END_782691,
     .address = 0x782685,
     .length = 12,
     .game = THUNK_GAME,
     .ours = THUNK_OURS,
     .closer_length = 2,
     .closer_game = {0x58, 0xc3},
     .thunk_float = 0x20},
}};
// A thunk from its first byte: its call's rel32, its multiply (the game's own, in front of the window), the window.
inline constexpr uint32_t THUNK_CALL_FIELD = 0x27;
inline constexpr uint32_t THUNK_MULTIPLY = 0x31;
inline constexpr uint32_t THUNK_WINDOW = 0x35;
// The 20-byte element copy at the end of an append: four sites that follow each other, one group, and the check site
// behind the last. The game's: three movss pairs through xmm0 (the first store through rdx, which the code in front
// made rax + rcx*4) and one 8-byte pair through rdx. Ours: five dword pairs through edx, a nop at both ends.
inline constexpr std::array<StlfRow, 4> COPY_ROWS = {{
    {.label = LABEL_STLF_DEFC29,
     .address = 0xdefc29,
     .length = 9,
     .game = {0xf3, 0x41, 0x0f, 0x10, 0x06, 0xf3, 0x0f, 0x11, 0x02},
     .ours = {0x41, 0x8b, 0x56, 0x00, 0x89, 0x54, 0x88, 0x00, 0x90}},
    {.label = LABEL_STLF_DEFC32,
     .address = 0xdefc32,
     .length = 12,
     .game = {0xf3, 0x41, 0x0f, 0x10, 0x46, 0x04, 0xf3, 0x0f, 0x11, 0x44, 0x88, 0x04},
     .ours = {0x41, 0x8b, 0x56, 0x04, 0x89, 0x54, 0x88, 0x04, 0x41, 0x8b, 0x56, 0x08}},
    {.label = LABEL_STLF_DEFC3E,
     .address = 0xdefc3e,
     .length = 12,
     .game = {0xf3, 0x41, 0x0f, 0x10, 0x46, 0x08, 0xf3, 0x0f, 0x11, 0x44, 0x88, 0x08},
     .ours = {0x89, 0x54, 0x88, 0x08, 0x41, 0x8b, 0x56, 0x0c, 0x89, 0x54, 0x88, 0x0c}},
    // Behind: inc dword ptr [r15 + 4], where the function's other ways to its end land.
    {.label = LABEL_STLF_DEFC4A,
     .closer = LABEL_STLF_END_DEFC53,
     .address = 0xdefc4a,
     .length = 9,
     .game = {0x49, 0x8b, 0x56, 0x0c, 0x48, 0x89, 0x54, 0x88, 0x0c},
     .ours = {0x41, 0x8b, 0x56, 0x10, 0x89, 0x54, 0x88, 0x10, 0x90},
     .closer_length = 4,
     .closer_game = {0x41, 0xff, 0x47, 0x04}},
}};
// Where the copy's runs start: lea rdx, [rcx*4]; add rdx, rax; je <the check site>, right in front of the first site.
inline constexpr uint32_t COPY_ENTRY = 0xdefc1c;
// Behind the check site: add rsp, 8, four pops, ret.
inline constexpr size_t COPY_FRAME_BYTES = 40;
inline constexpr size_t COPY_ELEMENT_BYTES = 20;
// Wrong store-forward rewrites, for this test's own control (-mutant <name>): the whole site in place of the plugin's
// bytes. The row's state cases must fail on each.
struct StlfMutant {
  const char* name = nullptr;
  SiteLabel label = LABEL_COUNT;
  std::array<uint8_t, 12> bytes = {};
};
inline constexpr std::array<StlfMutant, 10> STLF_MUTANTS = {{
    // The element copy's second load at [r14 + 0xc]: bytes 4..7 are the element's bytes 0xc..0xf.
    {.name = "Ca",
     .label = LABEL_STLF_DEFC32,
     .bytes = {0x41, 0x8b, 0x56, 0x0c, 0x89, 0x54, 0x88, 0x04, 0x41, 0x8b, 0x56, 0x08}},
    // Its last load at [r14 + 0xc] again: bytes 0x10..0x13 repeat the dword in front of them.
    {.name = "Cc", .label = LABEL_STLF_DEFC4A, .bytes = {0x41, 0x8b, 0x56, 0x0c, 0x89, 0x54, 0x88, 0x10, 0x90}},
    // unpcklps xmm4, xmm3; movq [rdi], xmm4: the pair swapped, and xmm4 changed.
    {.name = "K1a", .label = LABEL_STLF_3004F8B, .bytes = {0x0f, 0x14, 0xe3, 0x66, 0x0f, 0xd6, 0x27, 0x66, 0x90}},
    // movd [rdi], xmm0 for the movq: the second float is not stored.
    {.name = "K2a", .label = LABEL_STLF_3020033, .bytes = {0x0f, 0x14, 0xc1, 0x66, 0x0f, 0x7e, 0x07, 0x66, 0x90}},
    // unpcklps xmm2, xmm1; movq [rdi], xmm2: xmm2 as the destination.
    {.name = "K3a", .label = LABEL_STLF_AC356A, .bytes = {0x0f, 0x14, 0xd1, 0x66, 0x0f, 0xd6, 0x17, 0x66, 0x90}},
    // movss xmm0, xmm1 for the movaps: xmm0 keeps its upper lanes.
    {.name = "Ta",
     .label = LABEL_STLF_7825E5,
     .bytes = {0xf3, 0x0f, 0x10, 0xc1, 0x48, 0x8d, 0x64, 0x24, 0x08, 0xc3, 0xcc, 0xcc}},
    // add rsp, 8 for the lea: the flags change.
    {.name = "Tb",
     .label = LABEL_STLF_782685,
     .bytes = {0x0f, 0x28, 0xc1, 0x48, 0x83, 0xc4, 0x08, 0xc3, 0xcc, 0xcc, 0xcc, 0xcc}},
    // No ret: the int3 behind it.
    {.name = "Tc",
     .label = LABEL_STLF_7825E5,
     .bytes = {0x0f, 0x28, 0xc1, 0x48, 0x8d, 0x64, 0x24, 0x08, 0xcc, 0xcc, 0xcc, 0xcc}},
    // A 5-byte nop for the lea: the ret pops the push slot (entry rax's low dword under the thunk's float).
    {.name = "Td",
     .label = LABEL_STLF_782685,
     .bytes = {0x0f, 0x28, 0xc1, 0x0f, 0x1f, 0x44, 0x00, 0x00, 0xc3, 0xcc, 0xcc, 0xcc}},
    // The game's reload without its store: the float before the multiply.
    {.name = "Te",
     .label = LABEL_STLF_7825E5,
     .bytes = {0xf3, 0x0f, 0x10, 0x44, 0x24, 0x04, 0x48, 0x8d, 0x64, 0x24, 0x08, 0xc3}},
}};

// Wrong square roots, for this test's own control (-mutant <name>): a wrong rule in the test's reference, or wrong
// bytes written at the call site or the tail jump's site in place of the plugin's. The sites' runs must fail on each.
enum SqrtReferenceError : uint8_t {
  SQRT_REFERENCE_RIGHT,
  SQRT_NEGATIVE_POSITIVE_NAN,
  SQRT_MINUS_INFINITY_KEPT,
  SQRT_MINUS_ZERO_PLUS,
  SQRT_INFINITY_LARGEST,
  SQRT_QUIET_NAN_DEFAULT,
  SQRT_SIGNALING_NAN_KEPT,
  SQRT_DAZ_IGNORED,
  SQRT_DENORMALS_FLUSHED,
  SQRT_ROUND_NEAREST,
  SQRT_UPPER_LANES_ZERO,
};
struct SqrtMutant {
  const char* name = nullptr;
  SqrtReferenceError reference = SQRT_REFERENCE_RIGHT;
  bool tail_jump = false;
  uint8_t size = 0;
  std::array<uint8_t, 5> bytes = {};
};
inline constexpr std::array<SqrtMutant, 16> SQRT_MUTANTS = {{
    // The reference: a negative input gives the positive default NaN.
    {.name = "M-SQa", .reference = SQRT_NEGATIVE_POSITIVE_NAN},
    // The reference: minus infinity stays.
    {.name = "M-SQb", .reference = SQRT_MINUS_INFINITY_KEPT},
    // The reference: minus zero gives plus zero.
    {.name = "M-SQc", .reference = SQRT_MINUS_ZERO_PLUS},
    // The reference: infinity gives the largest float.
    {.name = "M-SQd", .reference = SQRT_INFINITY_LARGEST},
    // The reference: a quiet NaN gives the default NaN (its sign and payload lost).
    {.name = "M-SQe", .reference = SQRT_QUIET_NAN_DEFAULT},
    // The reference: a signaling NaN comes back as it is.
    {.name = "M-SQf", .reference = SQRT_SIGNALING_NAN_KEPT},
    // The reference: a denormal is not read as zero with DAZ set.
    {.name = "M-SQg", .reference = SQRT_DAZ_IGNORED},
    // The reference: a denormal is read as zero without DAZ.
    {.name = "M-SQh", .reference = SQRT_DENORMALS_FLUSHED},
    // The reference: always rounded to nearest (the 16 states then are not all run).
    {.name = "M-SQi", .reference = SQRT_ROUND_NEAREST},
    // The reference: xmm0's upper lanes zero.
    {.name = "M-SQj", .reference = SQRT_UPPER_LANES_ZERO},
    // rsqrtss xmm0, xmm0; nop
    {.name = "M-SQk", .size = 5, .bytes = {0xf3, 0x0f, 0x52, 0xc0, 0x90}},
    // sqrtps xmm0, xmm0; nop; nop
    {.name = "M-SQl", .size = 5, .bytes = {0x0f, 0x51, 0xc0, 0x90, 0x90}},
    // sqrtsd xmm0, xmm0; nop
    {.name = "M-SQm", .size = 5, .bytes = {0xf2, 0x0f, 0x51, 0xc0, 0x90}},
    // sqrtss xmm1, xmm0; nop
    {.name = "M-SQn", .size = 5, .bytes = {0xf3, 0x0f, 0x51, 0xc8, 0x90}},
    // The tail jump's bytes with a nop for the ret.
    {.name = "M-SQo", .tail_jump = true, .size = 5, .bytes = {0xf3, 0x0f, 0x51, 0xc0, 0x90}},
    // The tail jump's bytes at the call site: a ret where none belongs.
    {.name = "M-SQp", .size = 5, .bytes = {0xf3, 0x0f, 0x51, 0xc0, 0xc3}},
}};

// The square root sites the generator drops (sites.h lists the others): each keeps the game's call after the
// plugin's init.
inline constexpr std::array<uint32_t, 38> SQRT_DROPPED = {
    0x76633f, 0x76640b, 0x7664c2, 0x766cd9, 0x766f33, 0x76700f, 0x76708f, 0x76719b, 0x7672c9, 0x7686af,
    0x76871b, 0x76878a, 0x76886b, 0x768949, 0x76a782, 0x7971da, 0x7b2ffe, 0x821ffc, 0x8696c9, 0x86d741,
    0x95f499, 0xb0d5c3, 0xb27883, 0xb6c181, 0xc278db, 0xd88e24, 0xd88ebf, 0x162d43a, 0x173cffc, 0x174272f,
    0x2123fff, 0x24de574, 0x24de603, 0x2f56629, 0x301b134, 0x301d7dd, 0x30e5ffd, 0x319d8b8};

// Stand-ins for the loader's square root that do not answer as sqrtss does (the plugin's probe must refuse each): the
// positive default NaN for an input below zero; a signaling NaN as it came; plus zero for minus zero. Each decides on
// the input's bits: a compiler may take a float compare that picks between two NaNs for no choice at all.
float ATTILA64_GAME_CALL SqrtPositiveNan(float value) noexcept {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  if (bits > 0x80000000 && bits <= 0xff800000) {
    const uint32_t nan_bits = 0x7fc00000;
    std::memcpy(&value, &nan_bits, sizeof(value));
    return value;
  }
  return LoaderSqrt(value);
}
float ATTILA64_GAME_CALL SqrtSignalingKept(float value) noexcept {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  if ((bits & 0x7fc00000) == 0x7f800000 && (bits & 0x003fffff) != 0) return value;
  return LoaderSqrt(value);
}
float ATTILA64_GAME_CALL SqrtPlusZero(float value) noexcept {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  if (bits == 0x80000000) return 0.f;
  return LoaderSqrt(value);
}

// Stand-ins for a plugin copy's VirtualAlloc and VirtualProtect imports: Windows as it is, but for the maths kernels'
// block (by its size), which gets no memory, or no execute access.
LPVOID WINAPI NoKernelsAlloc(LPVOID address, SIZE_T size, DWORD type, DWORD protection) {
  if (size == game_code::KERNEL_BLOCK_BYTES) {
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return nullptr;
  }
  return VirtualAlloc(address, size, type, protection);
}
BOOL WINAPI NoKernelsProtect(LPVOID address, SIZE_T size, DWORD protection, PDWORD before) {
  if (size == game_code::KERNEL_BLOCK_BYTES && protection == PAGE_EXECUTE_READ) {
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
  }
  return VirtualProtect(address, size, protection, before);
}

// A scenery instance as far as the list sort reads the game's: the key, between two values that are not it.
struct SceneryInstance {
  std::array<uint8_t, 0x48> head = {};
  uint64_t before_key = 0;
  uint64_t key = 0;
  uint64_t after_key = 0;
};
static_assert(offsetof(SceneryInstance, before_key) == 0x48 && offsetof(SceneryInstance, key) == list_sort::KEY_OFFSET
              && offsetof(SceneryInstance, after_key) == 0x58);

// The list sort's tests, a bit each in ListSortFailures' result.
enum ListSortTest : uint32_t {
  LIST_SORT_S1 = 1 << 0,
  LIST_SORT_S2_SMALL = 1 << 1,
  LIST_SORT_S2_LARGE = 1 << 2,
  LIST_SORT_S3 = 1 << 3,
  LIST_SORT_S4 = 1 << 4,
  LIST_SORT_S5 = 1 << 5,
  LIST_SORT_S6 = 1 << 6,
  LIST_SORT_F0 = 1 << 7,
  LIST_SORT_ALL = (1 << 8) - 1,
};

// The calls a thread's list sort made of the game's own sort, here the fakes below: each puts its own number in.
struct ListSortCall {
  int target = 0;
  void** first = nullptr;
  void** last = nullptr;
  uint64_t depth = 0;
  bool operator==(const ListSortCall&) const = default;
};
static thread_local std::vector<ListSortCall> list_sort_calls;
template <int TARGET>
void ATTILA64_GAME_CALL RecordedListLoop(void** first, void** last, uint64_t depth) noexcept {
  list_sort_calls.push_back({.target = TARGET, .first = first, .last = last, .depth = depth});
}
template <int TARGET>
void ATTILA64_GAME_CALL RecordedListFinal(void** first, void** last) noexcept {
  list_sort_calls.push_back({.target = TARGET, .first = first, .last = last});
}
// A fake pair for each pair of game functions the windows call (four today): the loop's number is odd, its final
// pass's the next.
constexpr std::array<list_sort::ListSortFn, 4> LIST_LOOP_FAKES = {
    &RecordedListLoop<1>, &RecordedListLoop<3>, &RecordedListLoop<5>, &RecordedListLoop<7>};
constexpr std::array<list_sort::ListSortFinishFn, 4> LIST_FINAL_FAKES = {
    &RecordedListFinal<2>, &RecordedListFinal<4>, &RecordedListFinal<6>, &RecordedListFinal<8>};

// The census's stand-ins for a window's own two game functions: a loop that sorts for real, as the game's does,
// and a final pass that has nothing left to do. ORDER 0: by key, equal keys in the order they came in; 1: by key,
// equal keys in reverse; 2: no sort at all.
template <int ORDER>
void ATTILA64_GAME_CALL SortingListLoop(void** first, void** last, uint64_t) noexcept {
  if constexpr (ORDER == 1) {
    std::reverse(first, last);
  }
  if constexpr (ORDER != 2) {
    std::stable_sort(first, last, [](const void* left, const void* right) {
      return list_sort::KeyOf(left) < list_sort::KeyOf(right);
    });
  }
}
void ATTILA64_GAME_CALL IdleListFinal(void**, void**) noexcept {}
// The census entries with control M20 (every window counted as the first), in the windows' order.
constexpr auto M20_CENSUS_ENTRIES = []<size_t... INDEX>(std::index_sequence<INDEX...>) {
  return std::array<list_sort::ListSortFn, list_sort::WINDOW_COUNT>{
      &list_sort::CensusListEntry<list_sort::WINDOW_LABELS[INDEX], 20>...};
}(std::make_index_sequence<list_sort::WINDOW_COUNT>{});
// The list sort's memory through its seam: counted, and none for the call list_sort_failing_allocation names (from 1;
// 0: none fails). The number is set while no sort runs. Each block has marked bytes behind it, which a sort that
// stays inside its buffer leaves alone (ListCanaryHeld, for the thread's last block).
static std::atomic<uint32_t> list_sort_allocations = 0;
static uint32_t list_sort_failing_allocation = 0;
constexpr size_t LIST_CANARY_BYTES = 64;
constexpr std::byte LIST_CANARY = std::byte{0xa5};
static thread_local std::span<const std::byte> list_sort_canary;
std::byte* CountedListAllocate(size_t bytes) noexcept {
  if (list_sort_allocations.fetch_add(1) + 1 == list_sort_failing_allocation) return nullptr;
  auto* block = new (std::nothrow) std::byte[bytes + LIST_CANARY_BYTES];
  if (block != nullptr) {
    std::fill_n(block + bytes, LIST_CANARY_BYTES, LIST_CANARY);
    list_sort_canary = {block + bytes, LIST_CANARY_BYTES};
  }
  return block;
}
static std::atomic<uint32_t> list_sort_log_lines = 0;
void CountedListLog(const char*, ...) noexcept {
  ++list_sort_log_lines;
}

// Runs the tests of `tests` (ListSortTest bits) on list_sort::SortByKey50<MUTANT> and returns the ones that failed.
template <int MUTANT>
uint32_t ListSortFailures(uint32_t tests) {
  const auto loop_target = reinterpret_cast<uintptr_t>(LIST_LOOP_FAKES[0]);
  const auto final_target = reinterpret_cast<uintptr_t>(LIST_FINAL_FAKES[0]);
  constexpr uint64_t DEPTH = 0x5a17;
  // Keys whose bits [lowest, lowest + span) are random and whose other bits are one random value in all. The first
  // key has every bit of the span and the second none, so two or more items are out of order, the span is exact, and
  // no key before the first shows which bits vary.
  const auto fill = [](std::span<SceneryInstance> items, uint32_t span, uint32_t lowest, std::mt19937_64* random) {
    const uint64_t varying = (~uint64_t{0} >> (64 - span)) << lowest;
    const uint64_t shared = (*random)() & ~varying;
    for (SceneryInstance& item : items) {
      item.before_key = (*random)();
      item.key = shared | ((*random)() & varying);
      item.after_key = (*random)();
    }
    if (items.size() >= 2) {
      items[0].key = shared | varying;
      items[1].key = shared;
    }
  };
  // A list of `count` pointers to the items in their order, from the first again behind the last.
  const auto list_of = [](std::span<SceneryInstance> items, size_t count) {
    std::vector<void*> list(count);
    for (size_t index = 0; index < count; ++index) {
      list[index] = &items[index % items.size()];
    }
    return list;
  };
  // The sort under test puts a list in std::stable_sort's order by key, and calls nothing of the game.
  const auto sorts_list_as_stable = [&](std::vector<void*> list) {
    std::vector<void*> expected = list;
    std::stable_sort(expected.begin(), expected.end(), [](const void* left, const void* right) {
      return static_cast<const SceneryInstance*>(left)->key < static_cast<const SceneryInstance*>(right)->key;
    });
    list_sort_calls.clear();
    list_sort::SortByKey50<MUTANT>(list.data(), list.data() + list.size(), DEPTH, loop_target, final_target);
    return list == expected && list_sort_calls.empty();
  };
  const auto sorts_as_stable = [&](std::span<SceneryInstance> items) {
    return sorts_list_as_stable(list_of(items, items.size()));
  };
  uint32_t failed = 0;
  std::mt19937_64 random(0x1600);
  const auto random_below = [&random](uint64_t bound) { return static_cast<uint32_t>(random() % bound); };

  // T-S1: random lists; the span of the varying key bits and its lowest bit drawn per list, so packed lists, pair
  // lists and odd numbers of passes all occur.
  if ((tests & LIST_SORT_S1) != 0) {
    for (const size_t count : {0, 1, 2, 31, 32, 33, 255, 256, 257, 4095, 65537}) {
      std::vector<SceneryInstance> items(count);
      for (int round = 0; round < ((count > 5000) ? 6 : 24); ++round) {
        const uint32_t span = 1 + random_below(64);
        fill(items, span, random_below(65 - span), &random);
        if (!sorts_as_stable(items)) {
          failed |= LIST_SORT_S1;
        }
      }
    }
  }

  // T-S2: 2 to 5 distinct keys, all keys equal, a list in order and lists in reverse order, at a size of the
  // insertion and at one of the passes.
  for (const auto& [test, count] : {std::pair<uint32_t, size_t>{LIST_SORT_S2_SMALL, 20}, {LIST_SORT_S2_LARGE, 5000}}) {
    if ((tests & test) == 0) continue;
    std::vector<SceneryInstance> items(count);
    const auto holds_with_keys = [&](const auto& key_at) {
      for (size_t index = 0; index < count; ++index) {
        items[index].key = key_at(index);
      }
      if (!sorts_as_stable(items)) {
        failed |= test;
      }
    };
    for (uint64_t distinct = 2; distinct <= 5; ++distinct) {
      // The largest first and the smallest second: out of order for certain.
      holds_with_keys([&](size_t index) -> uint64_t {
        if (index < 2) return 0x7000 + ((index == 0) ? (distinct - 1) : 0);
        return 0x7000 + random_below(distinct);
      });
    }
    holds_with_keys([](size_t) { return uint64_t{0x7000}; });
    holds_with_keys([](size_t index) { return uint64_t{index / 3}; });
    holds_with_keys([count](size_t index) { return uint64_t{count - index}; });
    holds_with_keys([count](size_t index) { return uint64_t{(count - index) / 3}; });
  }

  // T-S3: one varying bit at 0, 31, 32 and 63 (bit 63 set and clear: an unsigned order); keys that differ in a middle
  // byte only; all 64 bits varying, which no packed item holds (at 1000 items: 20 are sorted by insertion). Then keys
  // that vary in two bits with whole digits between them that no key varies in, which the passes skip: bits 0 and
  // 20 (packed items) and bits 0 and 63 (pairs), the bits between them shared and not all 0.
  if ((tests & LIST_SORT_S3) != 0) {
    for (const size_t count : {20, 1000}) {
      std::vector<SceneryInstance> items(count);
      for (const auto& [span, lowest] :
           {std::pair<uint32_t, uint32_t>{1, 0}, {1, 31}, {1, 32}, {1, 63}, {8, 24}, {64, 0}}) {
        fill(items, span, lowest, &random);
        if (!sorts_as_stable(items)) {
          failed |= LIST_SORT_S3;
        }
      }
    }
    std::vector<SceneryInstance> items(1000);
    for (const uint64_t high_bit : {uint64_t{1} << 20, uint64_t{1} << 63}) {
      const uint64_t shared = random() & ~(high_bit | 1);
      for (SceneryInstance& item : items) {
        item.key = shared | ((random() & 1) * high_bit) | (random() & 1);
      }
      items[0].key = shared | high_bit | 1;
      items[1].key = shared;
      if (!sorts_as_stable(items)) {
        failed |= LIST_SORT_S3;
      }
    }
  }

  // T-S4: the last span a packed item holds and the first it does not, at list lengths around a power of two.
  if ((tests & LIST_SORT_S4) != 0) {
    for (const size_t count : {64, 65, 4096, 4097, 65536, 65537}) {
      std::vector<SceneryInstance> items(count);
      const auto index_bits = static_cast<uint32_t>(std::bit_width(count - 1));
      for (const uint32_t span : {64 - index_bits, 65 - index_bits}) {
        for (const uint32_t lowest : {uint32_t{0}, 64 - span}) {
          fill(items, span, lowest, &random);
          if (!sorts_as_stable(items)) {
            failed |= LIST_SORT_S4;
          }
        }
      }
    }
  }

  // T-S5: the game's layout around the key: the value before it orders the items the other way round.
  if ((tests & LIST_SORT_S5) != 0) {
    for (const size_t count : {20, 1000}) {
      std::vector<SceneryInstance> items(count);
      fill(items, 64, 0, &random);
      for (SceneryInstance& item : items) {
        item.before_key = ~item.key;
      }
      if (!sorts_as_stable(items)) {
        failed |= LIST_SORT_S5;
      }
    }
  }

  // T-S6: six threads sort at once, each 10,000 lists whose lengths grow and shrink, so a thread's buffer is taken
  // again with what the list before left in it. A buffer grows by doubling: a thread that asks for memory more than
  // 16 times is not keeping its own.
  if ((tests & LIST_SORT_S6) != 0) {
    const auto product_allocate = list_sort::allocate;
    list_sort::allocate = &CountedListAllocate;
    list_sort_failing_allocation = 0;
    list_sort_allocations = 0;
    constexpr size_t THREADS = 6;
    constexpr size_t LARGEST = 20000;
    std::atomic<bool> all_sorted = true;
    std::vector<std::thread> threads;
    for (size_t thread = 0; thread < THREADS; ++thread) {
      threads.emplace_back([&, thread] {
        std::mt19937_64 thread_random(0x56 + thread);
        std::vector<SceneryInstance> items(LARGEST);
        for (int list = 0; list < 10000; ++list) {
          const uint64_t size_class = thread_random() % 16;
          size_t count = 33 + (thread_random() % 600);
          if (size_class == 0) {
            count = thread_random() % (LARGEST + 1);
          } else if (size_class < 4) {
            count = thread_random() % 40;
          }
          const auto span = static_cast<uint32_t>(1 + (thread_random() % 64));
          const std::span<SceneryInstance> listed = std::span(items).first(count);
          fill(listed, span, static_cast<uint32_t>(thread_random() % (65 - span)), &thread_random);
          if (!sorts_as_stable(listed)) {
            all_sorted = false;
          }
        }
      });
    }
    for (std::thread& thread : threads) {
      thread.join();
    }
    const uint32_t allocations = list_sort_allocations;
    if (!all_sorted || allocations == 0 || allocations > THREADS * 16) {
      failed |= LIST_SORT_S6;
    }
    list_sort::allocate = product_allocate;
  }

  // T-F0: the ways to the game's own sort, each on a thread that has no buffer yet. A case's thread runs alone.
  if ((tests & LIST_SORT_F0) != 0) {
    const auto product_allocate = list_sort::allocate;
    list_sort::allocate = &CountedListAllocate;
    std::vector<SceneryInstance> items(5000);
    fill(items, 64, 0, &random);
    bool held = true;
    // The game's two parts were called once each, the loop first, with the list's range and the caller's depth, the
    // list is as it came, and the seam was asked `allocations` times since the case began.
    const auto went_to_game = [&](const std::vector<void*>& list, const std::vector<void*>& before,
                                  uint32_t allocations) {
      auto** const first = const_cast<void**>(list.data());
      return list_sort_calls
                 == std::vector<ListSortCall>{{.target = 1, .first = first, .last = first + list.size(), .depth = DEPTH},
                                              {.target = 2, .first = first, .last = first + list.size()}}
             && list == before && list_sort_allocations == allocations;
    };
    // The sort under test on `list`, from a clean record of the game's calls.
    const auto sort = [&](std::vector<void*>* list) {
      list_sort_calls.clear();
      list_sort::SortByKey50<MUTANT>(list->data(), list->data() + list->size(), DEPTH, loop_target, final_target);
    };

    // A list of exactly the limit is sorted here, in a buffer of the limit's size that the sort stays inside.
    list_sort_failing_allocation = 0;
    list_sort_allocations = 0;
    std::thread([&] {
      held = held && sorts_list_as_stable(list_of(items, list_sort::CAP)) && list_sort_allocations == 1
             && list_sort::scratch.capacity == list_sort::CAP
             && std::ranges::all_of(list_sort_canary, [](std::byte value) { return value == LIST_CANARY; });
    }).join();

    // Case 1: one item over the limit. No memory is asked for.
    list_sort_failing_allocation = 0;
    list_sort_allocations = 0;
    std::thread([&] {
      std::vector<void*> list = list_of(items, list_sort::CAP + 1);
      const std::vector<void*> before = list;
      sort(&list);
      held = held && went_to_game(list, before, 0);
    }).join();

    // Case 2: no memory for the thread's first buffer.
    list_sort_failing_allocation = 1;
    list_sort_allocations = 0;
    std::thread([&] {
      std::vector<void*> list = list_of(items, 1000);
      const std::vector<void*> before = list;
      sort(&list);
      held = held && went_to_game(list, before, 1) && list_sort::scratch.buffer == nullptr && list_sort::scratch.capacity == 0;
    }).join();

    // Case 3: a buffer for 1000 items, then no memory for 5000. The thread then has no buffer at all: that is read
    // here, before a list that fits the freed one could write into it. The next list asks for memory again.
    list_sort_failing_allocation = 2;
    list_sort_allocations = 0;
    std::thread([&] {
      held = held && sorts_as_stable(std::span(items).first(1000)) && list_sort_allocations == 1;
      std::vector<void*> list = list_of(items, items.size());
      const std::vector<void*> before = list;
      sort(&list);
      held = held && went_to_game(list, before, 2) && list_sort::scratch.buffer == nullptr && list_sort::scratch.capacity == 0;
      if (!held) return;
      held = sorts_as_stable(std::span(items).first(500)) && list_sort_allocations == 3;
    }).join();

    if (!held) {
      failed |= LIST_SORT_F0;
    }
    list_sort_failing_allocation = 0;
    list_sort::allocate = product_allocate;
  }
  return failed;
}

// L-R0d: the census's one-frame file (list_sort.hpp's FrameTrace) through the sort and two of its wrong variants.
struct SortFrameCounts {
  bool whole = false;  // the file's mark is there and its last list ends with the file
  size_t lists = 0;
  size_t tie_lists = 0;               // lists with two equal keys that did not come in order
  std::array<size_t, 3> differ = {};  // lists not in std::stable_sort's order after: the sort, M1, M11
};
using FrameSortFn = list_sort::SortPath (*)(void**, void**, uint64_t, uintptr_t, uintptr_t) noexcept;
// The sort, M1 (an insertion past equal keys) and M11 (a backward scatter).
constexpr std::array<FrameSortFn, 3> FRAME_SORTS = {
    &list_sort::SortByKey50<0>, &list_sort::SortByKey50<1>, &list_sort::SortByKey50<11>};
// The file reader's exit codes: none is a count of failed checks' usual size, EXIT_SKIPPED (77) or 1.
enum SortFileExit : int { SORT_FILE_PASS = 0, SORT_FILE_FAIL = 81, SORT_FILE_INVALID = 82 };

}  // namespace

int wmain(int argc, wchar_t** argv) {
  // The reader of a census start's one-frame file, for the -sortfile form below and for the DLL cases' own lists.
  // INVALID: no file, an empty one or a cut one. FAIL: the sort leaves a list out of order, or the frame holds ties
  // that came out of order and neither control differs on any list.
  const auto sort_frame_verdict = [](const SortFrameCounts& counts) {
    if (!counts.whole || counts.lists == 0) return SORT_FILE_INVALID;
    if (counts.differ[0] != 0 || (counts.tie_lists != 0 && counts.differ[1] + counts.differ[2] == 0)) {
      return SORT_FILE_FAIL;
    }
    return SORT_FILE_PASS;
  };
  // Each list is built again from its keys, on instances that lie in the order of the pointers the game's lay in, and
  // goes through each of `sorts` (FRAME_SORTS; a test's own to show the verdicts).
  const auto sort_frame_through_controls = [](std::span<const char> frame,
                                              const std::array<FrameSortFn, 3>& sorts) {
    const auto key_before = [](const void* left, const void* right) {
      return list_sort::KeyOf(left) < list_sort::KeyOf(right);
    };
    SortFrameCounts counts;
    if (frame.size() < list_sort::TRACE_MAGIC.size()
        || !std::equal(list_sort::TRACE_MAGIC.begin(), list_sort::TRACE_MAGIC.end(), frame.begin())) {
      return counts;
    }
    size_t at = list_sort::TRACE_MAGIC.size();
    std::vector<std::array<uint64_t, 2>> items;  // key, pointer less the list's lowest
    std::vector<size_t> by_address;
    std::vector<SceneryInstance> instances;
    std::vector<void*> list;
    std::array<uint32_t, 2> head = {};  // the window's address, the item count
    while (frame.size() - at >= sizeof(head)) {
      std::memcpy(head.data(), frame.data() + at, sizeof(head));
      at += sizeof(head);
      if ((frame.size() - at) / sizeof(items[0]) < head[1]) return counts;
      items.resize(head[1]);
      std::memcpy(items.data(), frame.data() + at, items.size() * sizeof(items[0]));
      at += items.size() * sizeof(items[0]);
      by_address.resize(items.size());
      for (size_t index = 0; index < items.size(); ++index) {
        by_address[index] = index;
      }
      std::ranges::sort(by_address, {}, [&](size_t index) { return items[index][1]; });
      instances.assign(items.size(), {});
      list.resize(items.size());
      for (size_t place = 0; place < items.size(); ++place) {
        instances[place].key = items[by_address[place]][0];
        list[by_address[place]] = &instances[place];
      }
      std::vector<void*> expected = list;
      std::stable_sort(expected.begin(), expected.end(), key_before);
      ++counts.lists;
      if (list != expected && std::ranges::adjacent_find(expected, {}, &list_sort::KeyOf) != expected.end()) {
        ++counts.tie_lists;
      }
      for (size_t sort = 0; sort < sorts.size(); ++sort) {
        std::vector<void*> sorted = list;
        sorts[sort](sorted.data(), sorted.data() + sorted.size(), 0,
                    reinterpret_cast<uintptr_t>(&SortingListLoop<0>), reinterpret_cast<uintptr_t>(&IdleListFinal));
        if (sorted != expected) {
          ++counts.differ[sort];
        }
      }
    }
    counts.whole = at == frame.size();
    return counts;
  };
  // A census start's one-frame file alone, offline: no game range and no DLL (the sort is this test's own copy of
  // list_sort.hpp). The sort must keep every list in std::stable_sort's order; where the frame holds lists with ties
  // that came out of order, M1 or M11 must not. Exit SORT_FILE_PASS, SORT_FILE_FAIL or SORT_FILE_INVALID.
  // The form of before, `<dll> <game ELF> -sortfile <file>`, reads no file and is INVALID: it must not run the whole
  // test and end with that one's PASS line.
  const bool old_sort_file_form = argc > 3 && std::wcscmp(argv[3], L"-sortfile") == 0;
  if (old_sort_file_form || (argc > 1 && std::wcscmp(argv[1], L"-sortfile") == 0)) {
    std::vector<char> frame;
    if (!old_sort_file_form && argc > 2) {
      std::ifstream frame_file(argv[2], std::ios::binary);
      frame.assign(std::istreambuf_iterator<char>(frame_file), std::istreambuf_iterator<char>());
    }
    const SortFrameCounts counts = sort_frame_through_controls(frame, FRAME_SORTS);
    std::printf("sort file: %zu bytes, %zu lists, %zu with ties that came out of order; lists not in "
                "std::stable_sort's order after the sort %zu, after M1 %zu, after M11 %zu\n",
                frame.size(), counts.lists, counts.tie_lists, counts.differ[0], counts.differ[1], counts.differ[2]);
    const SortFileExit verdict = sort_frame_verdict(counts);
    switch (verdict) {
      case SORT_FILE_PASS:
        std::printf("PASS: %s\n", ((counts.tie_lists != 0) ? "the controls differ on the frame's ties"
                                                           : "no list with ties out of order, the test's own tie "
                                                             "lists stand as the control"));
        break;
      case SORT_FILE_FAIL:
        std::printf("FAIL: %s\n", ((counts.differ[0] != 0) ? "the sort leaves lists out of order"
                                                           : "neither control differs on a frame with ties"));
        break;
      default: std::printf("INVALID: no one-frame file, an empty one or a cut one\n"); break;
    }
    return verdict;
  }
  // First, before anything else can map there. Executable: the references are the game's own code.
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game range 0x400000..0x527d000 is taken\n");
    return EXIT_SKIPPED;
  }
  if (argc < 3) {
    std::printf("SKIPPED: game_code_test.exe <renodx_attila64.dll> <game ELF> [-bench], or game_code_test.exe "
                "-sortfile <one-frame file>\n");
    return EXIT_SKIPPED;
  }
  uint32_t part = 1;
  uint32_t part_count = 1;
  if (argc > 3 && std::wcscmp(argv[3], L"-part") == 0
      && (argc < 5 || swscanf_s(argv[4], L"%u/%u", &part, &part_count) != 2 || part == 0 || part > part_count)) {
    std::printf("FAIL: -part <k>/<n>, k from 1 to n\n");
    return 1;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[2], &image); mapped != 0) return mapped;
  char exe_dir[MAX_PATH];
  GetModuleFileNameA(nullptr, exe_dir, MAX_PATH);
  *std::strrchr(exe_dir, '\\') = '\0';
  LoaderApi api = MakeApi(exe_dir, image.end);
  const auto at = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };

  // The DLL file holds the row's word as one whole string of its own (a zero byte before and after): a batch tool
  // looks for exactly that and refuses a game-code arm on a DLL without the row. The ini key is a wide string, and
  // the word inside a longer line (or a line ending in it, which a linker may merge the word into) is not that.
  {
    using std::string_view_literals::operator""sv;
    std::ifstream dll_file(argv[1], std::ios::binary);
    const std::string dll_bytes{std::istreambuf_iterator<char>(dll_file), std::istreambuf_iterator<char>()};
    Expect(dll_bytes.find("\0game code\0"sv) != std::string::npos,
           "dll: the file holds the row's word \"game code\" as a whole string");
  }

  // The scenery list sort. Its own body first, then each wrong variant on the test that must catch it.
  {
    list_sort::loader_log = &CountedListLog;
    const uint32_t list_sort_failed = ListSortFailures<0>(LIST_SORT_ALL);
    if (list_sort_failed != 0) {
      std::printf("  list sort: failed tests (ListSortTest bits) %#x\n", list_sort_failed);
    }
    Expect(list_sort_failed == 0,
           "list sort: std::stable_sort's order on every list (T-S1..S6) and the game's own sort for a list over the "
           "limit or without memory (T-F0)");
    struct ListSortControl {
      uint32_t (*failures)(uint32_t tests);
      uint32_t test;
      const char* what;
    };
    // The wrong variants run here, on the thread whose buffer the run above grew to its largest: one whose passes
    // write past a list's own part of the buffer (the packed index one bit short, the counts of unmasked bits) stays
    // inside that buffer.
    for (const auto& [failures_of, test, what] : std::initializer_list<ListSortControl>{
             {.failures = &ListSortFailures<1>,
              .test = LIST_SORT_S2_SMALL,
              .what = "list sort control M1: an insertion past equal keys fails T-S2"},
             {.failures = &ListSortFailures<2>,
              .test = LIST_SORT_S3,
              .what = "list sort control M2: digits from (the keys' OR ^ the first key) | 1 fail T-S3"},
             {.failures = &ListSortFailures<3>,
              .test = LIST_SORT_S4,
              .what = "list sort control M3: a packed index one bit short fails T-S4"},
             {.failures = &ListSortFailures<4>,
              .test = LIST_SORT_S1,
              .what = "list sort control M4: the second count table not summed fails T-S1"},
             {.failures = &ListSortFailures<5>,
              .test = LIST_SORT_S1,
              .what = "list sort control M5: a descending order fails T-S1"},
             {.failures = &ListSortFailures<6>,
              .test = LIST_SORT_S5,
              .what = "list sort control M6: the key read at +0x48 fails T-S5"},
             {.failures = &ListSortFailures<7>,
              .test = LIST_SORT_S2_SMALL,
              .what = "list sort control M7: the in-order test turned round fails T-S2"},
             {.failures = &ListSortFailures<7>,
              .test = LIST_SORT_S2_LARGE,
              .what = "list sort control M7: the in-order test turned round fails T-S2's long lists too"},
             {.failures = &ListSortFailures<10>,
              .test = LIST_SORT_F0,
              .what = "list sort control M10: no game sort without memory fails T-F0"},
             {.failures = &ListSortFailures<11>,
              .test = LIST_SORT_S2_LARGE,
              .what = "list sort control M11: a backward scatter fails T-S2"},
             {.failures = &ListSortFailures<12>,
              .test = LIST_SORT_S3,
              .what = "list sort control M12: a signed key order fails T-S3"},
             {.failures = &ListSortFailures<14>,
              .test = LIST_SORT_S6,
              .what = "list sort control M14: a grown buffer's size not kept fails T-S6"},
             {.failures = &ListSortFailures<16>,
              .test = LIST_SORT_F0,
              .what = "list sort control M16: the size kept after a failed growth fails T-F0"},
             {.failures = &ListSortFailures<23>,
              .test = LIST_SORT_S3,
              .what = "list sort control: a skipped digit that still swaps the buffers fails T-S3"},
             {.failures = &ListSortFailures<24>,
              .test = LIST_SORT_S4,
              .what = "list sort control: counts of key bits past the varying ones fail T-S4"},
         }) {
      Expect(failures_of(test) == test, what);
    }
    Expect(list_sort_log_lines == 1, "list sort: one log line for all the lists that went to the game's sort");
  }

  // Another image's bytes are never run: the test fails here instead of crashing in them.
  const bool image_read = HeldRangeUnchanged(HALF_RANGE, false) && HeldRangeUnchanged(ROWS_RANGE, false);
  Expect(image_read, "the mapped image holds the half and the sprite rows as the design read them");
  if (!image_read) {
    std::printf("FAIL: %d checks, %d failure(s)\n", checks, failures);
    return 1;
  }

  // The thunk, entered with rdi = in, rsi = out. Ours: a register-exact runner of the game's own bytes (load a whole
  // state, run, store a whole state), emitted here because the state includes rsp on a test stack and MXCSR. It saves
  // only the System V callee-saved registers itself (rbx, rbp, r12-r15); rsi, rdi and xmm6-15, which the host's MS ABI
  // keeps, are saved by the compiler around the call because Thunk is sysv_abi. TLS slots (the TEB's TlsSlots at
  // gs:0x1480) carry what no register may, so threads may run it at once: the out pointer, the code's address, rax
  // while the capture stores the rest, where code that ends in the image goes on (the capture, or the bench's runner),
  // a mark the stub's second way out leaves, and the bench runner's own rsp and end of rows.
  const DWORD out_slot = TlsAlloc();
  const DWORD target_slot = TlsAlloc();
  const DWORD rax_slot = TlsAlloc();
  const DWORD exit_slot = TlsAlloc();
  const DWORD fallback_slot = TlsAlloc();
  const DWORD runner_rsp_slot = TlsAlloc();
  const DWORD runner_end_slot = TlsAlloc();
  const DWORD ymm_target_slot = TlsAlloc();
  if (std::max({out_slot, target_slot, rax_slot, exit_slot, fallback_slot, runner_rsp_slot, runner_end_slot,
                ymm_target_slot})
      >= 64) {
    std::printf("FAIL: no TLS slot below 64 for the thunk\n");
    return 1;
  }
  const auto tls_offset = [](DWORD slot) { return static_cast<uint32_t>(0x1480 + (8 * slot)); };
  auto* thunk_code = static_cast<uint8_t*>(api.code_near_game(0x400));
  uintptr_t capture = 0;
  uintptr_t exit_pad = 0;
  uintptr_t fallback_pad = 0;
  uintptr_t rows_runner = 0;
  uintptr_t rows_runner_next = 0;
  {
    uint8_t* code = thunk_code;
    const auto emit = [&](std::initializer_list<uint8_t> bytes) { code = std::copy(bytes.begin(), bytes.end(), code); };
    const auto emit_value = [&](uint64_t value, size_t size) {
      std::memcpy(code, &value, size);
      code += size;
    };
    // `opcode` with [`base` + displacement32] and register `number` (a general or an xmm one; base below r8).
    const auto emit_access = [&](bool wide, std::initializer_list<uint8_t> opcode, uint8_t number, uint8_t base,
                                 size_t displacement) {
      if (wide || number >= 8) {
        emit({static_cast<uint8_t>(0x40 | (wide ? 0x08 : 0) | ((number >= 8) ? 0x04 : 0))});
      }
      emit(opcode);
      emit({static_cast<uint8_t>(0x80 | ((number & 7) << 3) | base)});
      emit_value(displacement, 4);
    };
    // gs:[slot] with register `number` below r8: prefix, REX.W, opcode, [disp32] without a base.
    const auto emit_tls = [&](std::initializer_list<uint8_t> opcode, uint8_t number, DWORD slot) {
      emit({0x65, 0x48});
      emit(opcode);
      emit({static_cast<uint8_t>((number << 3) | 0x04), 0x25});
      emit_value(tls_offset(slot), 4);
    };
    emit({0x53, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57});  // push rbx, rbp, r12-r15
    emit_access(true, {0x89}, RSP, RSI, offsetof(CpuState, host_rsp));     // mov [rsi + host_rsp], rsp
    emit_access(false, {0x0f, 0xae}, 3, RSI, offsetof(CpuState, host_mxcsr));  // stmxcsr [rsi + host_mxcsr]
    emit_tls({0x89}, RSI, out_slot);                                       // mov gs:[out], rsi
    emit_access(false, {0x0f, 0xae}, 2, RDI, offsetof(CpuState, mxcsr));   // ldmxcsr [rdi + mxcsr]
    for (uint8_t number = 0; number < 16; ++number) {
      // movups xmm, [rdi + ..]
      emit_access(false, {0x0f, 0x10}, number, RDI, offsetof(CpuState, xmm) + (16 * number));
    }
    emit_access(true, {0x8b}, RSP, RDI, 8 * RSP);  // mov rsp, [rdi + rsp]: the test stack
    // push qword [rdi + flags]; popfq (the push's slot is the test stack's [rsp - 8], which code under test may write)
    emit_access(false, {0xff}, 6, RDI, offsetof(CpuState, flags));
    emit({0x9d});
    for (const uint8_t number : {0, 1, 2, 3, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 7}) {
      emit_access(true, {0x8b}, number, RDI, 8 * number);  // mov reg, [rdi + ..]; rdi last
    }
    emit({0x65, 0xff, 0x24, 0x25});  // jmp qword gs:[target]
    emit_value(tls_offset(target_slot), 4);

    capture = reinterpret_cast<uintptr_t>(code);
    emit_tls({0x89}, RAX, rax_slot);  // mov gs:[rax slot], rax
    emit_tls({0x8b}, RAX, out_slot);  // mov rax, gs:[out]
    for (const uint8_t number : {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}) {
      emit_access(true, {0x89}, number, RAX, 8 * number);  // mov [rax + ..], reg (rsp included)
    }
    emit_access(false, {0x0f, 0xae}, 3, RAX, offsetof(CpuState, mxcsr));  // stmxcsr [rax + mxcsr]
    for (uint8_t number = 0; number < 16; ++number) {
      // movups [rax + ..], xmm
      emit_access(false, {0x0f, 0x11}, number, RAX, offsetof(CpuState, xmm) + (16 * number));
    }
    // Back on the host's stack (a mov leaves the flags), then the flags, the code's rax and the host's MXCSR.
    emit_access(true, {0x8b}, RSP, RAX, offsetof(CpuState, host_rsp));  // mov rsp, [rax + host_rsp]
    fault_resume = reinterpret_cast<uintptr_t>(code);
    emit({0x9c});                                                       // pushfq; pop qword [rax + flags]
    emit_access(false, {0x8f}, 0, RAX, offsetof(CpuState, flags));
    emit_tls({0x8b}, 1, rax_slot);                                      // mov rcx, gs:[rax slot]; mov [rax], rcx
    emit_access(true, {0x89}, 1, RAX, 8 * RAX);
    emit_access(false, {0x0f, 0xae}, 2, RAX, offsetof(CpuState, host_mxcsr));  // ldmxcsr [rax + host_mxcsr]
    emit({0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5d, 0x5b, 0xc3});   // pop r15-r12, rbp, rbx; ret

    // Where code that ends in the image goes on: jmp qword gs:[exit].
    exit_pad = reinterpret_cast<uintptr_t>(code);
    emit({0x65, 0xff, 0x24, 0x25});
    emit_value(tls_offset(exit_slot), 4);
    // The stub's second way out, marked: mov byte gs:[mark], 1 (no register, no flag), the game's instruction that
    // stood at SPRITE_ROWS_FALLBACK, and on to the one after it.
    fallback_pad = reinterpret_cast<uintptr_t>(code);
    emit({0x65, 0xc6, 0x04, 0x25});
    emit_value(tls_offset(fallback_slot), 4);
    emit({0x01});
    code = std::copy(ROWS_SCRATCH_STORE.begin(), ROWS_SCRATCH_STORE.end(), code);
    emit({0xe9});
    emit_value(uint64_t{SPRITE_ROWS_FALLBACK} + ROWS_SCRATCH_STORE.size() - (reinterpret_cast<uintptr_t>(code) + 4), 4);
    // The bench's runner, entered with rdi = rows: each row's four registers loaded, rbp = rsp + 0x94 as the game's
    // loop has it, the code at gs:[target] entered; where that code ends (gs:[exit] = the next row's label here) the
    // next row, up to gs:[end]. r12 is the cursor: the region and the stub keep it.
    rows_runner = reinterpret_cast<uintptr_t>(code);
    emit({0x53, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57});  // push rbx, rbp, r12-r15
    emit_tls({0x89}, RSP, runner_rsp_slot);                              // mov gs:[runner rsp], rsp
    emit({0x49, 0x89, 0xfc});                                            // mov r12, rdi
    const uint8_t* next_row = code;
    emit({0x49, 0x8b, 0x24, 0x24});                                      // mov rsp, [r12]
    emit({0x49, 0x8b, 0x5c, 0x24, 0x08});                                // mov rbx, [r12 + 8]
    emit({0x4d, 0x8b, 0x6c, 0x24, 0x10});                                // mov r13, [r12 + 16]
    emit({0x4d, 0x8b, 0x7c, 0x24, 0x18});                                // mov r15, [r12 + 24]
    emit({0x48, 0x8d, 0xac, 0x24, 0x94, 0x00, 0x00, 0x00});              // lea rbp, [rsp + 0x94]
    emit({0x65, 0xff, 0x24, 0x25});                                      // jmp qword gs:[target]
    emit_value(tls_offset(target_slot), 4);
    rows_runner_next = reinterpret_cast<uintptr_t>(code);
    emit({0x49, 0x83, 0xc4, 0x20});                                      // add r12, 32
    emit({0x65, 0x4c, 0x3b, 0x24, 0x25});                                // cmp r12, gs:[end]
    emit_value(tls_offset(runner_end_slot), 4);
    emit({0x72, static_cast<uint8_t>(next_row - (code + 2))});           // jb next_row
    emit_tls({0x8b}, RSP, runner_rsp_slot);                              // mov rsp, gs:[runner rsp]
    emit({0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5d, 0x5b, 0xc3});  // pop r15-r12, rbp, rbx; ret
    Expect(code <= thunk_code + 0x400, "the thunk fits its code");
    FlushInstructionCache(GetCurrentProcess(), thunk_code, static_cast<size_t>(code - thunk_code));
  }
  fault_out_slot = out_slot;
  // One run of the code at `target` from `in`; *out holds what the code left (rax..r15, flags, MXCSR, xmm). Code that
  // ends in the image ends at the capture; the mark of the stub's second way out is taken off first.
  const auto run = [&](uintptr_t target, const CpuState& in, CpuState* out) {
    TlsSetValue(target_slot, reinterpret_cast<void*>(target));
    TlsSetValue(exit_slot, reinterpret_cast<void*>(capture));
    TlsSetValue(fallback_slot, nullptr);
    reinterpret_cast<Thunk>(thunk_code)(&in, out);
  };
  const auto fallback_taken = [&] { return TlsGetValue(fallback_slot) != nullptr; };
  // The upper halves of ymm0-15, which the thunk does not carry: two pads around a run, for the cases of the AVX2
  // stub's vzeroupper alone (legacy SSE code is slow on some CPUs while an upper half is not zero, so the other runs
  // never load one). The first loads the 16 upper halves from the memory behind the pads and goes on at
  // gs:[ymm target]; the second, where the code ends, stores them there, zeroes them for the host's code and goes on
  // at the capture. Neither changes a general register, a flag, MXCSR or the low half of an xmm register. Run only
  // where the CPU and Windows have AVX2, on one thread at a time.
  const cpu_isa::CpuFeatures cpu = cpu_isa::ReadCpuFeatures();
  const bool avx2_here = (cpu_isa::SupportedIsa(cpu).avx2 == cpu_isa::ISA_USABLE);
  // The AVX-512 stub's instruction sets (with them AVX2 is here too: cpu_isa.hpp's rule).
  const bool avx512_here = (cpu_isa::SupportedIsa(cpu).avx512vl == cpu_isa::ISA_USABLE);
  constexpr size_t YMM_PADS_BYTES = 0x180;
  auto* ymm_load = static_cast<uint8_t*>(api.code_near_game(YMM_PADS_BYTES + sizeof(YmmUppers)));
  auto* ymm_uppers = reinterpret_cast<YmmUppers*>(ymm_load + YMM_PADS_BYTES);
  uintptr_t ymm_capture = 0;
  {
    uint8_t* code = ymm_load;
    // VEX.256.66.0F3A.W0 `opcode` /r ib with [rip + the register's upper half] and imm8 = 1: vinserti128 ymm, ymm,
    // m128, 1 (0x38; the first source is the register itself) or vextracti128 m128, ymm, 1 (0x39; no first source).
    const auto emit_uppers = [&](uint8_t opcode) {
      for (uint8_t number = 0; number < 16; ++number) {
        const uint8_t first_source = ((opcode == 0x38) ? number : uint8_t{0});
        const std::array<uint8_t, 5> instruction = {0xc4, static_cast<uint8_t>((number < 8) ? 0xe3 : 0x63),
                                                    static_cast<uint8_t>(((~first_source & 0xf) << 3) | 0x05), opcode,
                                                    static_cast<uint8_t>(((number & 7) << 3) | 0x05)};
        code = std::copy(instruction.begin(), instruction.end(), code);
        const auto displacement = static_cast<int32_t>(reinterpret_cast<const uint8_t*>(&(*ymm_uppers)[number])
                                                       - (code + sizeof(int32_t) + 1));
        std::memcpy(code, &displacement, sizeof(displacement));
        code += sizeof(displacement);
        *code++ = 1;
      }
    };
    emit_uppers(0x38);
    const std::array<uint8_t, 4> jump_to_target = {0x65, 0xff, 0x24, 0x25};  // jmp qword gs:[ymm target]
    code = std::copy(jump_to_target.begin(), jump_to_target.end(), code);
    const uint32_t target_offset = tls_offset(ymm_target_slot);
    std::memcpy(code, &target_offset, sizeof(target_offset));
    code += sizeof(target_offset);
    ymm_capture = reinterpret_cast<uintptr_t>(code);
    emit_uppers(0x39);
    const std::array<uint8_t, 4> zero_and_jump = {0xc5, 0xf8, 0x77, 0xe9};  // vzeroupper; jmp capture
    code = std::copy(zero_and_jump.begin(), zero_and_jump.end(), code);
    const auto to_capture = static_cast<int32_t>(static_cast<intptr_t>(capture)
                                                 - reinterpret_cast<intptr_t>(code + sizeof(int32_t)));
    std::memcpy(code, &to_capture, sizeof(to_capture));
    code += sizeof(to_capture);
    Expect(code <= ymm_load + YMM_PADS_BYTES, "the upper halves' pads fit their code");
    FlushInstructionCache(GetCurrentProcess(), ymm_load, static_cast<size_t>(code - ymm_load));
  }
  // One run as `run`'s with `uppers` in the upper halves of ymm0-15 going in: what the code left in them.
  const auto run_uppers = [&](uintptr_t target, const CpuState& in, const YmmUppers& uppers) {
    *ymm_uppers = uppers;
    TlsSetValue(ymm_target_slot, reinterpret_cast<void*>(target));
    TlsSetValue(target_slot, ymm_load);
    TlsSetValue(exit_slot, reinterpret_cast<void*>(ymm_capture));
    TlsSetValue(fallback_slot, nullptr);
    CpuState out;
    reinterpret_cast<Thunk>(thunk_code)(&in, &out);
    return *ymm_uppers;
  };
  // The first field two states differ in, or nullptr. `flags_mask`: the flag bits that count.
  const auto difference = [](const CpuState& a, const CpuState& b, uint64_t flags_mask) -> const char* {
    if (a.gpr != b.gpr) return "a general register";
    if (((a.flags ^ b.flags) & flags_mask) != 0) return "the flags";
    if (a.mxcsr != b.mxcsr) return "MXCSR";
    if (a.xmm != b.xmm) return "an xmm register";
    return nullptr;
  };

  // The references: the half's own bytes, and the region's with each of its 20 calls (each right after a
  // mov rdi, rbp) pointed at that copy and a jump to the capture after its last instruction.
  auto* reference = static_cast<uint8_t*>(api.code_near_game(HALF_BYTES + (ROWS_REGION_END - ROWS_REGION) + 5));
  uint8_t* reference_half = reference;
  uint8_t* reference_rows = reference + HALF_BYTES;
  std::memcpy(reference_half, at(HALF_ENTRY), HALF_BYTES);
  std::memcpy(reference_rows, at(ROWS_REGION), ROWS_REGION_END - ROWS_REGION);
  size_t calls = 0;
  bool calls_to_half = true;
  for (size_t offset = 0; offset + 8 <= ROWS_REGION_END - ROWS_REGION; ++offset) {
    uint8_t* call = reference_rows + offset;
    if (call[0] != 0x48 || call[1] != 0x89 || call[2] != 0xef || call[3] != 0xe8) continue;
    int32_t displacement = 0;
    std::memcpy(&displacement, call + 4, sizeof(displacement));
    calls_to_half = calls_to_half && ROWS_REGION + offset + 8 + displacement == HALF_ENTRY;
    displacement =
        static_cast<int32_t>(reinterpret_cast<intptr_t>(reference_half) - reinterpret_cast<intptr_t>(call + 8));
    std::memcpy(call + 4, &displacement, sizeof(displacement));
    ++calls;
  }
  // Calls that are not the ones read would run elsewhere: fail before any copy runs.
  const bool calls_read = (calls == ROWS_CALLS && calls_to_half);
  Expect(calls_read, "the region: 20 calls of the half, each after a mov rdi, rbp");
  if (!calls_read) {
    std::printf("FAIL: %d checks, %d failure(s)\n", checks, failures);
    return 1;
  }
  {
    uint8_t* jump = reference_rows + (ROWS_REGION_END - ROWS_REGION);
    const auto back = static_cast<int32_t>(static_cast<intptr_t>(exit_pad) - reinterpret_cast<intptr_t>(jump + 5));
    jump[0] = 0xe9;
    std::memcpy(jump + 1, &back, sizeof(back));
  }
  FlushInstructionCache(GetCurrentProcess(), reference, HALF_BYTES + (ROWS_REGION_END - ROWS_REGION) + 5);

  std::mt19937_64 random(0x5eed1127);
  const auto random_state_from = [](std::mt19937_64* generator) {
    CpuState state;
    for (uint64_t& value : state.gpr) {
      value = (*generator)();
    }
    state.flags = 0x202 | ((*generator)() & ARITHMETIC_FLAGS);
    for (auto& xmm : state.xmm) {
      for (uint8_t& byte : xmm) {
        byte = static_cast<uint8_t>((*generator)());
      }
    }
    return state;
  };
  const auto random_state = [&] { return random_state_from(&random); };
  Arena arena;
  const auto arena_at = [&](size_t offset) { return reinterpret_cast<uintptr_t>(arena.bytes.data() + offset); };

  // A run of no code (the target is the capture itself) gives back its state, rsp included. The controls: one flag, one
  // MXCSR flag, one bit of a general register (not rsp) and one byte of an xmm register flipped going in come back
  // flipped, and the compare must see each; one byte of the memory flipped is a different Arena.
  {
    bool identity = true;
    bool flag_seen = true;
    bool mxcsr_seen = true;
    bool gpr_seen = true;
    bool xmm_seen = true;
    bool arena_seen = true;
    for (int iteration = 0; iteration < 1000; ++iteration) {
      CpuState in = random_state();
      in.gpr[RSP] = arena_at(ARENA_RSP);
      CpuState out;
      run(capture, in, &out);
      identity = identity && difference(in, out, ~uint64_t{0}) == nullptr;
      CpuState flipped = in;
      flipped.flags ^= FLAG_CF;
      CpuState flipped_out;
      run(capture, flipped, &flipped_out);
      flag_seen = flag_seen && difference(out, flipped_out, ~uint64_t{0}) != nullptr
                  && (out.flags ^ flipped_out.flags) == FLAG_CF;
      flipped = in;
      flipped.mxcsr ^= MXCSR_PRECISION;
      run(capture, flipped, &flipped_out);
      mxcsr_seen = mxcsr_seen && difference(out, flipped_out, ~uint64_t{0}) != nullptr
                   && flipped_out.mxcsr == (in.mxcsr ^ MXCSR_PRECISION);
      const size_t gpr = (RSP + 1 + (random() % 15)) % 16;
      const uint64_t gpr_bit = uint64_t{1} << (random() % 64);
      flipped = in;
      flipped.gpr[gpr] ^= gpr_bit;
      run(capture, flipped, &flipped_out);
      gpr_seen = gpr_seen && difference(out, flipped_out, ~uint64_t{0}) != nullptr
                 && (out.gpr[gpr] ^ flipped_out.gpr[gpr]) == gpr_bit;
      const size_t xmm = random() % 16;
      const size_t xmm_byte = random() % 16;
      flipped = in;
      flipped.xmm[xmm][xmm_byte] ^= 0x80;
      run(capture, flipped, &flipped_out);
      xmm_seen = xmm_seen && difference(out, flipped_out, ~uint64_t{0}) != nullptr
                 && (out.xmm[xmm][xmm_byte] ^ flipped_out.xmm[xmm][xmm_byte]) == 0x80;
      Arena changed = arena;
      changed.bytes[random() % changed.bytes.size()] ^= 1;
      arena_seen = arena_seen && !(changed == arena);
    }
    Expect(identity, "harness: a run of no code gives back every register, the flags and MXCSR");
    Expect(flag_seen, "harness control: one flag flipped is a difference");
    Expect(mxcsr_seen, "harness control: one MXCSR flag flipped is a difference");
    Expect(gpr_seen, "harness control: one bit of a general register flipped is a difference");
    Expect(xmm_seen, "harness control: one byte of an xmm register flipped is a difference");
    Expect(arena_seen, "harness control: one byte of the memory flipped is a difference");
  }

  // The reference half, called (its return address on the test stack points at the capture), A/A: twice from the same
  // state, the same state and memory out; [rdi] untouched.
  {
    bool same = true;
    bool input_kept = true;
    for (int iteration = 0; iteration < 100000; ++iteration) {
      const auto x = static_cast<uint32_t>(random());
      arena = {};
      std::memcpy(arena.bytes.data() + ARENA_INPUT, &x, sizeof(x));
      std::memcpy(arena.bytes.data() + ARENA_RSP, &capture, sizeof(capture));
      const Arena before = arena;
      CpuState in = random_state();
      in.gpr[RSP] = arena_at(ARENA_RSP);
      in.gpr[RDI] = arena_at(ARENA_INPUT);
      CpuState first;
      run(reinterpret_cast<uintptr_t>(reference_half), in, &first);
      const Arena first_arena = arena;
      arena = before;
      CpuState second;
      run(reinterpret_cast<uintptr_t>(reference_half), in, &second);
      same = same && difference(first, second, ~uint64_t{0}) == nullptr && first_arena == arena;
      input_kept = input_kept && std::memcmp(arena.bytes.data() + ARENA_INPUT, &x, sizeof(x)) == 0
                   && first.gpr[RSP] == in.gpr[RSP] + 8;
    }
    Expect(same, "A/A: the reference half twice from one state gives one state and memory");
    Expect(input_kept, "the reference half leaves [rdi] and returns through the test stack");
    // A known answer, so A/A cannot pass on code that did nothing: the half of 1.0f is 0x3c00.
    arena = {};
    std::memcpy(arena.bytes.data() + ARENA_INPUT, &FLOAT_ONE, sizeof(FLOAT_ONE));
    std::memcpy(arena.bytes.data() + ARENA_RSP, &capture, sizeof(capture));
    CpuState in = random_state();
    in.gpr[RSP] = arena_at(ARENA_RSP);
    in.gpr[RDI] = arena_at(ARENA_INPUT);
    CpuState out;
    run(reinterpret_cast<uintptr_t>(reference_half), in, &out);
    Expect(static_cast<uint16_t>(out.gpr[RAX]) == HALF_ONE, "the reference half of 1.0f is 0x3c00");
  }

  // The reference region over one row, A/A: random frame, row and objects (any bits), twice from the same state.
  // rbp = rsp + 0x94, as the game's loop sets it before the region.
  const auto row_state = [&] {
    for (uint8_t& byte : arena.bytes) {
      byte = static_cast<uint8_t>(random());
    }
    CpuState in = random_state();
    in.gpr[RSP] = arena_at(ARENA_RSP);
    in.gpr[RBP] = arena_at(ARENA_RSP) + 0x94;
    in.gpr[RBX] = arena_at(ARENA_ROW);
    in.gpr[R13] = arena_at(ARENA_R13);
    in.gpr[R15] = arena_at(ARENA_R15);
    return in;
  };
  {
    bool same = true;
    bool kept = true;
    for (int iteration = 0; iteration < 10000; ++iteration) {
      const CpuState in = row_state();
      const Arena before = arena;
      CpuState first;
      run(reinterpret_cast<uintptr_t>(reference_rows), in, &first);
      const Arena first_arena = arena;
      arena = before;
      CpuState second;
      run(reinterpret_cast<uintptr_t>(reference_rows), in, &second);
      same = same && difference(first, second, ~uint64_t{0}) == nullptr && first_arena == arena;
      kept = kept && first.gpr[RSP] == in.gpr[RSP] && first.gpr[RBP] == in.gpr[RBP] && first.gpr[RBX] == in.gpr[RBX]
             && first.gpr[R13] == in.gpr[R13] && first.gpr[R15] == in.gpr[R15];
    }
    Expect(same, "A/A: the reference region twice from one state gives one state and memory");
    Expect(kept, "the reference region keeps rsp, rbp, rbx, r13 and r15");
    // A known answer over the random fill: every source 1.0f (the two products 1.0f x 1.0f), so each of the 20 words is
    // 0x3c00 but the region's constant 0 at +0x24.
    const CpuState in = row_state();
    for (const size_t source : {0x08, 0x10, 0x2c, 0x30, 0x34, 0x38, 0x40, 0x64, 0x68, 0x6c}) {
      std::memcpy(arena.bytes.data() + ARENA_RSP + source, &FLOAT_ONE, sizeof(FLOAT_ONE));
    }
    for (size_t source = 0x1c; source < 0x44; source += 4) {
      std::memcpy(arena.bytes.data() + ARENA_R13 + source, &FLOAT_ONE, sizeof(FLOAT_ONE));
    }
    for (const size_t source : {0x60, 0x64}) {
      std::memcpy(arena.bytes.data() + ARENA_R15 + source, &FLOAT_ONE, sizeof(FLOAT_ONE));
    }
    CpuState out;
    run(reinterpret_cast<uintptr_t>(reference_rows), in, &out);
    bool words_known = true;
    for (size_t word = 0x10; word < 0x38; word += 2) {
      uint16_t value = 0;
      std::memcpy(&value, arena.bytes.data() + ARENA_ROW + word, sizeof(value));
      words_known = words_known && value == ((word == 0x24) ? 0 : HALF_ONE);
    }
    Expect(words_known, "the reference region with every source 1.0f writes 0x3c00 in each word but +0x24's 0");
  }

  // The row through the built DLL: copies under dll_cases\<case>\ (each its own module and globals), on the mapped
  // image. Only the game code row is installed (the other rows' install keys are 0, the engine values off), so the
  // only game bytes a case changes are the two held ranges and their sites' windows, put back before each case.
  wchar_t exe_dir_wide[MAX_PATH];
  GetModuleFileNameW(nullptr, exe_dir_wide, MAX_PATH);
  *std::wcsrchr(exe_dir_wide, L'\\') = L'\0';
  const std::wstring cases_dir = std::wstring(exe_dir_wide) + L"\\dll_cases";
  // PerfFix's own mutex of this process, held by the test: what init knows him by when no module is named
  // perffix64.dll (main.cpp: his module, or his mutex). The caller closes it.
  const auto perffix_mutex = [] {
    wchar_t name[64];
    std::swprintf(name, std::size(name), L"Local\\AttilaEngineFix_%lu", GetCurrentProcessId());
    return CreateMutexW(nullptr, FALSE, name);
  };
  const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
  CreateDirectoryW(cases_dir.c_str(), nullptr);
  std::vector<std::vector<uint8_t>> game_bytes;
  for (const HeldRange& range : HELD_RANGES) {
    game_bytes.emplace_back(at(range.lo - SITE_MARGIN), at(range.hi + SITE_MARGIN));
  }
  // The square root sites: what the game holds at one (the opcode, then the rel32 to the import's PLT entry), the
  // game's byte behind each, and what the import's slot holds at the next init_case (the tests' loader's function, or
  // a case's stand-in).
  constexpr size_t SQRT_SITE_COUNT = SQRT_CALLS.size() + SQRT_TAIL_JUMPS.size();
  const auto sqrt_game_bytes = [](uint8_t opcode, uint32_t address) {
    std::array<uint8_t, game_code::SQRT_CALL_BYTES.size()> bytes = {opcode};
    const auto displacement = static_cast<int32_t>(SQRT_PLT - (address + bytes.size()));
    std::memcpy(bytes.data() + 1, &displacement, sizeof(displacement));
    return bytes;
  };
  std::vector<uint8_t> sqrt_next_bytes;
  for (const auto& sites : {std::span<const uint32_t>(SQRT_CALLS), std::span<const uint32_t>(SQRT_TAIL_JUMPS)}) {
    for (const uint32_t address : sites) {
      sqrt_next_bytes.push_back(*at(address + game_code::SQRT_CALL_BYTES.size()));
    }
  }
  auto sqrt_function = reinterpret_cast<uintptr_t>(&LoaderSqrt);
  // The next init_case's copy gets this import pointed at the stand-in (nullptr: none; set back once it is done).
  const char* swapped_import = nullptr;
  // More bytes the next init_case changes by one bit beside its own (emptied once it has; the case changes them
  // back).
  std::vector<uint32_t> also_changed;
  // Bytes the next init_case writes over the game's before the DLL loads, as a party that hooked first (emptied once
  // it has; the next init_case after it has the game's bytes back where they are in a held range).
  std::vector<std::pair<uintptr_t, std::vector<uint8_t>>> also_written;
  void* import_stand_in = nullptr;
  // The sprite rows' form the next init_case's copy places (rows_stub_is_in and stubs_line expect it): this machine's
  // with the keys' defaults; a case that asks for another one sets it, and sets it back.
  game_code::StubForm machine_form = game_code::STUB_FORM_SSE2;
  if (avx512_here) {
    machine_form = game_code::STUB_FORM_AVX512;
  } else if (avx2_here) {
    machine_form = game_code::STUB_FORM_AVX2;
  }
  game_code::StubForm stub_form = machine_form;
  // A case that starts here starts with the fake loader refusing nothing (a case before it may have left bits it
  // never reached), then sets its own. The cases of rows_case and the shadows' do not come through here.
  const auto write_ini = [&](bool installed, bool stubs_wanted) {
    failing_patch_calls = 0;
    lying_patch_calls = 0;
    failing_code_calls = 0;
    skipping_code_calls = 0;
    DeleteFileW(ini_path.c_str());
    WritePrivateProfileStringW(INI_SECTION, INI_TWEAKS, L"0", ini_path.c_str());
    // The row's blocks from the fake loader's page, which these cases count, refuse and read (the test key
    // OwnNearCodeArm 0): the same blocks and bytes as in the plugin's own region, where the loader refuses nothing.
    // elf_sites_test.cpp runs every row with the plugin's region, and so do the other files' DLL cases.
    WritePrivateProfileStringW(INI_SECTION, INI_OWN_NEAR_CODE_ARM, L"0", ini_path.c_str());
    for (uint32_t row = 0; row < ROW_COUNT; ++row) {
      if (row == ROW_GAME_CODE && installed) continue;
      WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[row], L"0", ini_path.c_str());
    }
    if (!stubs_wanted) {
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FASTER_GAME_CODE, L"0", ini_path.c_str());
    }
    // The soldier pool, the scenery pool, the vegetation pool and the two detail pools are each a step of its own
    // behind this row with a hook of its own (soldier_pool_test.cpp has their cases), and so is the fatigue memo (on
    // without a key; fatigue_memo_test.cpp has its cases): off here, so the bytes and the code memory these cases count
    // are the row's.
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SOLDIER_POOL, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SCENERY_POOL, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_VEGETATION_POOL, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_DETAIL_POOL, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FATIGUE_MEMO, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_SECTION, INI_POSE_MULTIPLY, L"0", ini_path.c_str());
    // The stubs with a key of their own (the soldier lists' has-items byte, the billboard count's prefetch, the soldier
    // walk's prefetch, the part copy): only checked here; their own cases set the keys.
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_HAS_ITEMS, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FLAG_AHEAD, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SOLDIERS_AHEAD, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PART_COPY, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_BARRICADE_SEARCH, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_STEP_AHEAD, L"0", ini_path.c_str());
    // The list sort's windows too (on without a key): only checked here; the sort's own cases set the key (sort_ini).
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_OBJECT_LIST_SORT, L"0", ini_path.c_str());
  };
  // The row installed with its value key as `stubs_wanted` says, and the list sort's own value key at `sort_value`
  // (nullptr: no key, the sort's default).
  const auto sort_ini = [&](bool stubs_wanted, const wchar_t* sort_value) {
    write_ini(true, stubs_wanted);
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_OBJECT_LIST_SORT, sort_value, ini_path.c_str());
  };
  // The row's rewrites in place, the check sites behind them and the list sort's windows hold the game's bytes again.
  // They are in no held range, and a rewrite written too long reaches the check site behind it.
  const auto restore_rewrites = [&] {
    for (const Site& site : SITES) {
      if (site.row != ROW_GAME_CODE || (site.kind != SITE_PATCH && site.kind != SITE_CHECK && site.kind != SITE_SLOT_CALL)) {
        continue;
      }
      std::memcpy(at(site.address), site.window.data() + SITE_MARGIN, site.length);
    }
  };
  // The game's bytes back but for one bit of the byte at `changed` (0: none), one DLL copy loaded, the log emptied;
  // the copy, freed when the caller's binding of it goes out of scope (CaseCopy), and its init's result (-1: not
  // loaded).
  const auto init_case = [&](const wchar_t* folder, uintptr_t changed) {
    for (size_t index = 0; index < HELD_RANGES.size(); ++index) {
      std::memcpy(at(HELD_RANGES[index].lo - SITE_MARGIN), game_bytes[index].data(), game_bytes[index].size());
    }
    restore_rewrites();
    // Nor are the square root sites (a case before this one wrote them), their PLT entry and the import's slot.
    for (const uint32_t address : SQRT_CALLS) {
      std::memcpy(at(address), sqrt_game_bytes(0xe8, address).data(), game_code::SQRT_CALL_BYTES.size());
    }
    for (const uint32_t address : SQRT_TAIL_JUMPS) {
      std::memcpy(at(address), sqrt_game_bytes(0xe9, address).data(), game_code::SQRT_TAIL_BYTES.size());
    }
    std::memcpy(at(SQRT_PLT), SQRT_PLT_BYTES.data(), SQRT_PLT_BYTES.size());
    std::memcpy(at(SQRT_GOT), &sqrt_function, sizeof(sqrt_function));
    if (changed != 0) {
      *at(changed) ^= 1;
    }
    for (const uint32_t address : also_changed) {
      *at(address) ^= 1;
    }
    also_changed.clear();
    for (const auto& [address, bytes] : also_written) {
      std::memcpy(at(address), bytes.data(), bytes.size());
    }
    also_written.clear();
    const std::wstring directory = cases_dir + L"\\" + folder;
    CreateDirectoryW(directory.c_str(), nullptr);
    const std::wstring target = directory + L"\\" + MODULE_NAME;
    Expect(CopyFileW(argv[1], target.c_str(), FALSE) != FALSE, "a copy of the plugin DLL");
    const Plugin plugin = LoadUnpinnedPlugin(target.c_str());
    // One import of this copy pointed at a stand-in, when a case asked for it (fake_loader.hpp SwapImport); a case
    // checks that it took by swapped_import == nullptr.
    if (swapped_import != nullptr && plugin.init != nullptr && SwapImport(plugin, swapped_import, import_stand_in)) {
      swapped_import = nullptr;
    }
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    return CaseCopy(plugin, ((plugin.init != nullptr) ? plugin.init(&api) : -1));
  };
  const auto logged_line = [](const std::string& line) {
    const std::shared_lock lock(log_mutex);
    return std::ranges::find(log_lines, line) != log_lines.end();
  };
  // How often a whole line was logged.
  const auto logged_count = [](const std::string& line) {
    const std::shared_lock lock(log_mutex);
    return std::ranges::count(log_lines, line);
  };
  const auto site_line = [](const Site& site, const char* state) {
    char line[128];
    std::snprintf(line, sizeof(line), "renodx_attila64: site %s %#x: %s", LABEL_WORDS[site.label], site.address, state);
    return std::string(line);
  };
  const auto changed_line = [](const Site& site) {
    return std::string("renodx_attila64: site ") + LABEL_WORDS[site.label] + " changed after we patched it";
  };
  const auto holds_game_bytes = [&](const Site& site) {
    return std::memcmp(at(site.address), site.window.data() + SITE_MARGIN, site.length) == 0;
  };
  // The rows words of a loaded copy: applied, refused (this row's bit) and tried.
  const auto rows_are = [](const Plugin& plugin, uint32_t applied, uint32_t refused, uint32_t tried) {
    return plugin.block != nullptr && plugin.block->rows_applied == applied
           && (plugin.block->rows_refused & GAME_CODE) == refused && plugin.block->rows_tried == tried;
  };
  // The game start's count line. With the whole row written the sites in are all of the row's but the half's and the
  // sites whose stub has a key of its own (write_ini has them at 0), which are only checked, and the list sort's
  // windows, which are written with a value key of their own (code_sites leaves them out); with the value key 0 only
  // its check sites are in.
  const auto started_line = [](size_t sites) {
    return "renodx_attila64: game started: " + std::to_string(sites) + " sites unchanged";
  };
  const auto code_sites = static_cast<size_t>(
      std::ranges::count_if(SITES,
                            [](const Site& site) {
                              return site.row == ROW_GAME_CODE && site.kind != SITE_SLOT_CALL
                                     && game_code::STUBS[game_code::STUB_FORM_SSE2][site.label].key
                                            == game_code::STUB_KEY_NONE;
                            })
      - 1);
  const auto code_check_sites = static_cast<size_t>(std::ranges::count_if(
      SITES, [](const Site& site) { return site.row == ROW_GAME_CODE && site.kind == SITE_CHECK; }));
  const auto next_code = [&] { return reinterpret_cast<uintptr_t>(api.code_near_game(0)); };
  // The stubs' place in code memory handed out from `memory` on, after `lead` bytes: on the next cache line.
  const auto stubs_at = [](uintptr_t memory, size_t lead) {
    return (memory + lead + (game_code::BLOCK_ALIGNMENT - 1)) & ~uintptr_t{game_code::BLOCK_ALIGNMENT - 1};
  };
  // The sprite rows' site jumps to `stubs`, int3 after the jump; there the bytes of `stub_form`'s stub, its two jumps
  // leading to the game's code after the region and after the site, and int3 from the stub's end to its block's; behind
  // it the stubs with a key of their own, which no site jumps to here (write_ini), their jumps not filled in.
  const auto rows_stub_is_in = [&](uintptr_t stubs) {
    std::array<uint8_t, 6> jump = {0xe9, 0, 0, 0, 0, 0xcc};
    const auto displacement = static_cast<uint32_t>(stubs - (ROWS_SITE.address + 5));
    std::memcpy(jump.data() + 1, &displacement, sizeof(displacement));
    const game_code::Stub& stub = game_code::STUBS[stub_form][LABEL_SPRITE_ROWS];
    std::array<uint8_t, game_code::LAYOUT.bytes> block;
    block.fill(0xcc);
    std::ranges::copy(stub.code, block.begin());
    for (const Site& site : SITES) {
      const game_code::Stub& keyed = game_code::STUBS[stub_form][site.label];
      if (keyed.key != game_code::STUB_KEY_NONE) {
        std::ranges::copy(keyed.code, block.begin() + game_code::LAYOUT.offsets[site.label]);
      }
    }
    for (const game_code::StubExit& stub_exit : stub.exits) {
      const auto back = static_cast<uint32_t>(stub_exit.target - (stubs + stub_exit.rel32_offset + 4));
      std::memcpy(block.data() + stub_exit.rel32_offset, &back, sizeof(back));
    }
    return std::memcmp(at(ROWS_SITE.address), jump.data(), jump.size()) == 0
           && std::memcmp(at(stubs), block.data(), block.size()) == 0;
  };
  const size_t stubs_bytes = (game_code::BLOCK_ALIGNMENT - 1) + game_code::LAYOUT.bytes;
  // The maths step's first request for its pointer slots, after the stubs' (main.cpp), as a literal: 7 bytes of
  // alignment, the thirteen other forms' slots and atan2_lrint's behind them.
  constexpr size_t MATHS_SLOTS_BYTES = 119;
  static_assert(game_code::SLOT_FORM_COUNT == 13 && FORM_COUNT == 14);
  // The slots' place in code memory handed out from `memory` on by an init with only the game code row: behind the
  // gap and the stubs, at the next 8 bytes.
  const auto slots_at = [stubs_bytes](uintptr_t memory) {
    return (memory + game_code::LEAD_GAP_BYTES + stubs_bytes + (sizeof(uintptr_t) - 1)) & ~(sizeof(uintptr_t) - 1);
  };
  // The init's line of the store-forward kernels' places in a block at `kernels` while the forms whose slots lie below
  // `granted` (game_code.hpp FORM_SLOT) have their sites written: a 0 for each other form.
  const auto stlf_kernels_line = [](uintptr_t kernels, size_t granted) {
    const auto place = [&](MathsForm form) {
      return ((game_code::FORM_SLOT[form] < granted) ? (kernels + game_code::MATHS_ENTRIES[form]) : uintptr_t{0});
    };
    char line[192];
    std::snprintf(line, sizeof(line),
                  "renodx_attila64: game code: stlf kernels %#zx %#zx %#zx %#zx (28, 39, 54, 59 bytes)",
                  place(FORM_STLF_34F37F6), place(FORM_STLF_DCD0EB), place(FORM_STLF_DCD785), place(FORM_STLF_DCD83E));
    return std::string(line);
  };
  const auto stubs_line = [&](uintptr_t stubs) {
    char line[160];
    std::snprintf(line, sizeof(line), "renodx_attila64: game code stubs %#zx..%#zx (%s bytes at %#zx)", stubs,
                  stubs + game_code::LAYOUT.bytes, ROWS_STUB_WORDS[stub_form], stubs);
    return std::string(line);
  };
  // The groups' line of an init: `in` of the table's groups, and the first group out by its lead (nullptr: none).
  const auto groups_line = [](size_t in, const Site* first_out, Refusal refusal) {
    char line[160];
    const int length =
        std::snprintf(line, sizeof(line), "renodx_attila64: game code: %zu of %zu groups in", in, GROUP_COUNT);
    if (first_out != nullptr) {
      std::snprintf(line + length, sizeof(line) - static_cast<size_t>(length), ", first out %s (%s)",
                    LABEL_WORDS[first_out->label], REFUSAL_WORDS[refusal]);
    }
    return std::string(line);
  };
  // An init that left `out` of the row's groups out, the first of them `first_out`'s with `refusal`: the row is in
  // while one group is, and the groups' line says it once.
  const auto groups_in = [&](const Plugin& plugin, int result, size_t out, const Site& first_out, Refusal refusal) {
    const bool row_in = (out < GROUP_COUNT);
    return result == 0 && rows_are(plugin, (row_in ? GAME_CODE : 0), (row_in ? 0 : GAME_CODE), GAME_CODE)
           && Logged((row_in ? "sprites off, game code on" : "sprites off, game code off"))
           && logged_count(groups_line(GROUP_COUNT - out, &SITES[first_out.group], refusal)) == 1;
  };
  // Every site of the row after an init. `words_of(site)`: the words of the site's last line, nullptr for a start
  // without a refusal: `written_words` for the sprite rows' site and the rewrites in place, `call_words` for a call
  // site, the half's site and the check site only ever checked, a list sort window and a stub's site with a key of its
  // own checked with the words of a key at 0 (write_ini; the speed test's log check stops at any other site's "check
  // only"). Each site has that line once, a `skipped` line only when those are its words (a refused site
  // says so once), and holds our bytes exactly when the words say so (applied, or left in: not put back, or kept for
  // the site behind it).
  const auto row_sites_are = [&](const char* written_words, const char* call_words, const auto& words_of) {
    return std::ranges::all_of(SITES, [&](const Site& site) {
      if (site.row != ROW_GAME_CODE) return true;
      const char* words = words_of(site);
      if (words == nullptr && site.kind == SITE_CHECK) {
        words = "applied (game's bytes kept)";
      } else if (words == nullptr && site.label == LABEL_HALF_ENTRY) {
        words = ((std::string_view(written_words) == "checked (value 0)") ? written_words : "checked (check only)");
      } else if (words == nullptr
                 && (site.kind == SITE_SLOT_CALL
                     || game_code::STUBS[stub_form][site.label].key != game_code::STUB_KEY_NONE)) {
        words = "checked (value 0)";
      } else if (words == nullptr) {
        words = ((site.kind == SITE_CALL) ? call_words : written_words);
      }
      const std::string_view said = words;
      const std::string skipped = site_line(site, "skipped (");
      const auto skipped_lines = [&skipped] {
        const std::shared_lock lock(log_mutex);
        return std::ranges::count_if(log_lines,
                                     [&skipped](const std::string& line) { return line.starts_with(skipped); });
      }();
      return logged_count(site_line(site, words)) == 1 && skipped_lines == (said.starts_with("skipped (") ? 1 : 0)
             && holds_game_bytes(site)
                    != (said == "applied" || said == "its bytes could not be put back" || said.starts_with("kept ("));
    });
  };
  const auto no_site_out = [](const Site&) -> const char* { return nullptr; };
  // A game start of `plugin` with one bit of the byte at `address` changed, from an empty log: whether the changed
  // bit `row_bit` is set after it. The byte's bit goes back.
  const auto changed_at_start = [&](const Plugin& plugin, uint32_t row_bit, uintptr_t address) {
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    *at(address) ^= 1;
    plugin.game_started(&api);
    *at(address) ^= 1;
    return (plugin.block->rows_changed.load() & row_bit) != 0;
  };

  std::printf("  the row: in by default\n");
  {
    write_ini(true, true);
    const uintptr_t memory = next_code();
    const uintptr_t stubs = stubs_at(memory, game_code::LEAD_GAP_BYTES);
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(L"game_code_default", 0);
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
               && logged_line(site_line(HALF_SITE, "checked (check only)"))
               && logged_line(site_line(ROWS_SITE, "applied")) && logged_line(stubs_line(stubs))
               && Logged("sprites off, game code on")
               && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1 && !Logged("first out")
               && row_sites_are("applied", "applied", no_site_out),
           "row: in, the sprite rows' site applied, the half's site checked, the stubs' line, every group in");
    Expect(rows_stub_is_in(stubs) && holds_game_bytes(HALF_SITE)
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes + MATHS_SLOTS_BYTES,
           "row: the sprite rows' stub on a cache line past the gap with its two jumps into the game, its site's jump "
           "to it, the half's site the game's");
    if (plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0 && logged_line(started_line(code_sites))
                 && !Logged("changed after we patched it"),
             "game start: the written site and both held ranges are unchanged (our own jump is not a change)");
      // Each change after the init is seen at game start, in the range's site's words: a byte of the half's function
      // (the stub's other way calls it), that function's own site (not written: its whole range counts), a byte of
      // the sprite rows' range, and our jump itself.
      Expect(changed_at_start(plugin, GAME_CODE, HALF_RANGE.hi - 1) && logged_line(changed_line(HALF_SITE))
                 && !logged_line(changed_line(ROWS_SITE)) && logged_line(started_line(code_sites)),
             "game start: a changed byte of the half's function is seen");
      Expect(changed_at_start(plugin, GAME_CODE, HALF_SITE.address) && logged_line(changed_line(HALF_SITE))
                 && !logged_line(changed_line(ROWS_SITE)),
             "game start: a changed byte of the site that was only checked is seen");
      Expect(changed_at_start(plugin, GAME_CODE, ROWS_RANGE.lo) && logged_line(changed_line(ROWS_SITE))
                 && !logged_line(changed_line(HALF_SITE)),
             "game start: a changed byte of the sprite rows' range is seen");
      Expect(changed_at_start(plugin, GAME_CODE, ROWS_SITE.address + 1) && logged_line(changed_line(ROWS_SITE))
                 && !logged_line(changed_line(HALF_SITE)) && logged_line(started_line(code_sites - 1)),
             "game start: our changed jump is seen, once");
      const Site& entry_site = SITES[LABEL_PB_COPY_7465FE];
      Expect(changed_at_start(plugin, GAME_CODE, entry_site.address + game_code::CALL_SITE_SLOT_END)
                 && logged_line(changed_line(entry_site)) && !logged_line(changed_line(ROWS_SITE)),
             "game start: a changed byte of the entry copy's nop is seen");
    }
  }
  std::printf("  the row: the sprite rows' form\n");
  {
    // The value key GameCodeAvx2 = 0 places the SSE2 stub on any CPU, whatever GameCodeAvx512 says. With the keys at
    // their defaults Windows' answer decides (C-I): a copy whose GetEnabledXStateFeatures import is a stand-in
    // without the AVX state gets the SSE2 stub; one whose stand-in has it, with or without a part of the AVX-512
    // states (0x7, 0x67), the AVX2 stub where the CPU has the bits; one with all of them (0xe7) the AVX-512 stub
    // where the CPU has its bits. With all of them GameCodeAvx512 = 0 or the test arm SpriteRowsAvx512Arm = 0 takes
    // the AVX-512 stub out for the AVX2 stub, and GameCodeAvx2 = 0 both of them for the SSE2 stub.
    // Each time the form's bytes, its jumps and its words in the stubs' line; a copy that does not import the
    // function fails its case.
    struct FormCase {
      const wchar_t* folder = nullptr;
      const wchar_t* avx2_key = nullptr;     // GameCodeAvx2 (nullptr: no key)
      const wchar_t* avx512_key = nullptr;   // GameCodeAvx512 (nullptr: no key)
      const wchar_t* avx512_arm = nullptr;   // SpriteRowsAvx512Arm (nullptr: no key)
      DWORD64 (WINAPI* xstate)() = nullptr;  // the copy's GetEnabledXStateFeatures (nullptr: kernel32's)
      game_code::StubForm form = game_code::STUB_FORM_SSE2;
    };
    // What this CPU's own bits allow once Windows has every state on.
    cpu_isa::CpuFeatures with_every_state = cpu;
    with_every_state.enabled_state = 0xe7;
    const game_code::StubForm avx2_form = ((cpu_isa::SupportedIsa(with_every_state).avx2 == cpu_isa::ISA_USABLE)
                                               ? game_code::STUB_FORM_AVX2
                                               : game_code::STUB_FORM_SSE2);
    const auto every_state = []() -> DWORD64 { return 0xe7; };
    for (const FormCase& form_case :
         {FormCase{.folder = L"game_code_avx2_0", .avx2_key = L"0"},
          FormCase{.folder = L"game_code_xstate_3", .xstate = []() -> DWORD64 { return XSTATE_MASK_LEGACY; }},
          FormCase{.folder = L"game_code_xstate_7",
                   .xstate = []() -> DWORD64 { return XSTATE_MASK_LEGACY | XSTATE_MASK_AVX; },
                   .form = avx2_form},
          FormCase{.folder = L"game_code_xstate_67", .xstate = []() -> DWORD64 { return 0x67; }, .form = avx2_form},
          FormCase{.folder = L"game_code_xstate_e7", .xstate = every_state,
                   .form = ((cpu_isa::SupportedIsa(with_every_state).avx512vl == cpu_isa::ISA_USABLE)
                                ? game_code::STUB_FORM_AVX512
                                : avx2_form)},
          FormCase{.folder = L"game_code_xstate_e7_avx512_0", .avx512_key = L"0", .xstate = every_state, .form = avx2_form},
          FormCase{.folder = L"game_code_xstate_e7_arm_0", .avx512_arm = L"0", .xstate = every_state, .form = avx2_form},
          FormCase{.folder = L"game_code_xstate_e7_avx2_0", .avx2_key = L"0", .xstate = every_state},
          FormCase{.folder = L"game_code_xstate_e7_both_0", .avx2_key = L"0", .avx512_key = L"0", .xstate = every_state}}) {
      write_ini(true, true);
      if (form_case.avx2_key != nullptr) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, INI_GAME_CODE_AVX2, form_case.avx2_key, ini_path.c_str());
      }
      if (form_case.avx512_key != nullptr) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, INI_GAME_CODE_AVX512, form_case.avx512_key, ini_path.c_str());
      }
      if (form_case.avx512_arm != nullptr) {
        WritePrivateProfileStringW(INI_SECTION, INI_SPRITE_ROWS_AVX512_ARM, form_case.avx512_arm, ini_path.c_str());
      }
      if (form_case.xstate != nullptr) {
        swapped_import = "GetEnabledXStateFeatures";
        import_stand_in = reinterpret_cast<void*>(form_case.xstate);
      }
      stub_form = form_case.form;
      const uintptr_t stubs = stubs_at(next_code(), game_code::LEAD_GAP_BYTES);
      const auto [plugin, result] = init_case(form_case.folder, 0);
      char what[160];
      std::snprintf(what, sizeof(what), "form, case %ls: the copy imports GetEnabledXStateFeatures", form_case.folder);
      Expect(swapped_import == nullptr, what);
      swapped_import = nullptr;
      std::snprintf(what, sizeof(what), "form, case %ls: the %s stub is in with its jumps, named in the stubs' line",
                    form_case.folder, STUB_FORM_WORDS[form_case.form]);
      Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && logged_line(site_line(ROWS_SITE, "applied"))
                 && rows_stub_is_in(stubs) && logged_line(stubs_line(stubs)),
             what);
    }
    stub_form = machine_form;
  }
  std::printf("  the row: refusals by group\n");
  // One changed byte before the init takes the sprite group out and nothing more (G-1): the half's site says
  // `half_words` (the group's first refusal, `refusal`) and the sprite rows' `rows_words`, once each; no stub block is
  // asked for, so the only code memory taken is the maths slots'; every other group is in and the row with them. The
  // byte changed back, both sites are the game's. A byte of the half's function changed at the game's start is then
  // nothing of ours (G-13 a): no line, no bit.
  const auto sprite_group_out = [&](const wchar_t* folder, uintptr_t changed, const char* half_words,
                                    const char* rows_words, Refusal refusal) {
    write_ini(true, true);
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(folder, changed);
    *at(changed) ^= 1;
    const bool group_out =
        groups_in(plugin, result, 1, HALF_SITE, refusal)
        && row_sites_are("applied", "applied",
                         [&](const Site& site) -> const char* {
                           if (site.label == LABEL_HALF_ENTRY) return half_words;
                           return (site.label == LABEL_SPRITE_ROWS) ? rows_words : nullptr;
                         })
        && !Logged("game code stubs") && Logged("x87 maths slots 0x")
        && near_code_used - used_before == MATHS_SLOTS_BYTES;
    if (!group_out || plugin.game_started == nullptr) return false;
    *at(HALF_RANGE.hi - 1) ^= 1;
    plugin.game_started(&api);
    *at(HALF_RANGE.hi - 1) ^= 1;
    return plugin.block->rows_changed.load() == 0 && !Logged("changed after we patched it");
  };
  Expect(sprite_group_out(L"game_code_half_changed", HALF_RANGE.hi - 1, "skipped (HELD)", "skipped (HELD)",
                          REFUSAL_HELD),
         "group: a changed byte of the half's function takes the sprite group out, both its sites, and no other; "
         "that code changed again at the game's start is not ours to report");
  Expect(sprite_group_out(L"game_code_rows_changed", ROWS_RANGE.lo, "skipped (HELD)", "skipped (HELD)", REFUSAL_HELD),
         "group: a changed byte of the sprite rows' range takes the sprite group out alone");
  Expect(sprite_group_out(L"game_code_site_changed", ROWS_SITE.address, "skipped (HELD)", "skipped (DIFFERS)",
                          REFUSAL_HELD),
         "group: a changed byte of the sprite rows' site refuses it as its own, and its group alone");
  Expect(sprite_group_out(L"game_code_half_site_changed", HALF_SITE.address, "skipped (DIFFERS)", "skipped (HELD)",
                          REFUSAL_DIFFERS),
         "group: a changed byte of the half's site, which is only checked, takes the sprite group out alone");
  {
    // A changed byte of the entry copy's site (its nop, in its compare window): that call site's group alone is out,
    // in its own words, with a 0 for its kernel in the append kernels' line; every other group is in.
    const Site& entry_site = SITES[LABEL_PB_COPY_7465FE];
    write_ini(true, true);
    const auto [plugin, result] = init_case(L"game_code_entry_copy_changed", entry_site.address + 5);
    *at(entry_site.address + 5) ^= 1;
    Expect(groups_in(plugin, result, 1, entry_site, REFUSAL_DIFFERS)
               && row_sites_are("applied", "applied",
                                [&](const Site& site) -> const char* {
                                  return (site.label == entry_site.label) ? "skipped (DIFFERS)" : nullptr;
                                })
               && Logged("game code: push_back kernels 0x")
               && Logged(" 0 (53, 51, 42 bytes; slots asked 119 B, granted 13 of 13 forms)"),
           "group: a changed byte of the entry copy's site refuses it as its own, and its group alone");
  }
  {
    // G-15b: a byte in front of the half's site, in its compare window and in no held range: the half's site is
    // refused in the check loop and the sprite rows' site, which passed it, is its group's in the site loop, in one
    // line (the stub step says nothing more of it).
    write_ini(true, true);
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(L"group_half_margin", HALF_SITE.address - (SITE_MARGIN / 2));
    *at(HALF_SITE.address - (SITE_MARGIN / 2)) ^= 1;
    Expect(groups_in(plugin, result, 1, HALF_SITE, REFUSAL_NEIGHBOUR)
               && row_sites_are("applied", "applied",
                                [](const Site& site) -> const char* {
                                  if (site.label == LABEL_HALF_ENTRY) return "skipped (NEIGHBOUR)";
                                  return (site.label == LABEL_SPRITE_ROWS) ? "skipped (GROUP)" : nullptr;
                                })
               && !Logged("game code stubs") && near_code_used - used_before == MATHS_SLOTS_BYTES,
           "group: a changed byte in front of the half's site refuses it, and the sprite rows' site as its group's, "
           "once");
  }
  {
    // G-15: the first byte of the cell copy's check site. It lies in both rewrites' compare windows (they start 25
    // and 12 bytes in front of it), so each of the three says its own word in the check loop, once, and the group's
    // first refusal is the first rewrite's.
    write_ini(true, true);
    const Site& cell_check = SITES[LABEL_CELL_JMP_3064D14];
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(L"group_cell_check_differs", cell_check.address);
    *at(cell_check.address) ^= 1;
    Expect(groups_in(plugin, result, 1, cell_check, REFUSAL_NEIGHBOUR)
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes + MATHS_SLOTS_BYTES
               && row_sites_are("applied", "applied",
                                [](const Site& site) -> const char* {
                                  if (site.label == LABEL_CELL_JMP_3064D14) return "skipped (DIFFERS)";
                                  return (site.group == SITES[LABEL_CELL_JMP_3064D14].group) ? "skipped (NEIGHBOUR)"
                                                                                             : nullptr;
                                })
               && logged_line(site_line(ROWS_SITE, "applied")),
           "group: a changed check site of the cell copy takes its group out, the two rewrites unwritten; the sprite "
           "group and every call site are in");
  }
  {
    // G-15c: the last byte of the check site's compare window, behind both rewrites' windows: the check site alone
    // is refused in the check loop, and each rewrite, which passed it, says its group's word in the site loop,
    // once, and is never written.
    write_ini(true, true);
    const Site& cell_check = SITES[LABEL_CELL_JMP_3064D14];
    constexpr uint32_t LAST_WINDOW_BYTE =
        SITES[LABEL_CELL_JMP_3064D14].address + SITES[LABEL_CELL_JMP_3064D14].length + SITE_MARGIN - 1;
    static_assert(SITES[LABEL_CELL_COPY_3064D08].address + SITES[LABEL_CELL_COPY_3064D08].length + SITE_MARGIN
                  <= LAST_WINDOW_BYTE);
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(L"group_cell_check_window", LAST_WINDOW_BYTE);
    *at(LAST_WINDOW_BYTE) ^= 1;
    Expect(groups_in(plugin, result, 1, cell_check, REFUSAL_NEIGHBOUR)
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes + MATHS_SLOTS_BYTES
               && row_sites_are("applied", "applied",
                                [](const Site& site) -> const char* {
                                  if (site.label == LABEL_CELL_JMP_3064D14) return "skipped (NEIGHBOUR)";
                                  return (site.group == SITES[LABEL_CELL_JMP_3064D14].group) ? "skipped (GROUP)"
                                                                                             : nullptr;
                                })
               && logged_line(site_line(ROWS_SITE, "applied")),
           "group: a changed byte only the cell copy's check site sees refuses it, and each rewrite as its group's, "
           "once");
  }
  {
    // G-16: every call site's first byte changed: every call group is out before the maths step, which then makes no
    // kernels and takes no slots. The sprite and cell groups are in, and the row.
    write_ini(true, true);
    const size_t used_before = near_code_used;
    for (const CallSite& call : CALL_SITES) {
      also_changed.push_back(SITES[call.label].address);
    }
    const auto [plugin, result] = init_case(L"group_calls_differ", 0);
    for (const CallSite& call : CALL_SITES) {
      *at(SITES[call.label].address) ^= 1;
    }
    Expect(groups_in(plugin, result, CALL_SITES.size(),
                     SITES[std::ranges::min(CALL_SITES, {}, &CallSite::label).label], REFUSAL_DIFFERS)
               && row_sites_are("applied", "skipped (DIFFERS)", no_site_out)
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes,
           "group: with every call site refused before the maths step no kernels are made and no slots taken; the "
           "sprite and cell groups are in, and the row");
  }
  {
    // G-10: the same with the add-on's value key 0: the sprite group is out, the rest is checked and nothing taken.
    write_ini(true, false);
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(L"group_value_0_held", HALF_RANGE.hi - 1);
    *at(HALF_RANGE.hi - 1) ^= 1;
    Expect(groups_in(plugin, result, 1, HALF_SITE, REFUSAL_HELD)
               && row_sites_are("checked (value 0)", "checked (value 0)",
                                [](const Site& site) -> const char* {
                                  return (site.group == HALF_SITE.group) ? "skipped (HELD)" : nullptr;
                                })
               && !Logged("game code stubs") && !Logged("x87 maths") && near_code_used == used_before,
           "group: with the value key 0 a changed byte of the half's function still takes the sprite group out; the "
           "rest is checked, nothing written or taken");
  }
  {
    // The loader refuses the sprite rows' jump: its group is out after the stub block was taken (nothing points at
    // it), the half's line from before the refusal stays, and nothing was in that could come out.
    write_ini(true, true);
    const size_t used_before = near_code_used;
    failing_patch_calls = 1;
    const auto [plugin, result] = init_case(L"game_code_patch_refused", 0);
    Expect(failing_patch_calls == 0 && groups_in(plugin, result, 1, HALF_SITE, REFUSAL_WRITE_FAILED)
               && row_sites_are("applied", "applied",
                                [](const Site& site) -> const char* {
                                  return (site.label == LABEL_SPRITE_ROWS) ? "skipped (WRITE_FAILED)" : nullptr;
                                })
               && !Logged("game code stubs") && !Logged("check dropped (") && !Logged(": withdrawn (")
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes + MATHS_SLOTS_BYTES,
           "group: the sprite rows' jump refused by the loader takes the sprite group out, both sites the game's; "
           "every other group is in, nothing is dropped or withdrawn");
  }
  {
    // G-11: no code memory from the loader (the stubs' may be asked for: the fake loader counts nothing it refuses).
    // The half's site says so, the sprite rows' is its group's; the call sites have no slots and are only checked;
    // the rewrites in place need no code memory.
    write_ini(true, true);
    const size_t used_before = near_code_used;
    hook_mode = HOOK_NO_MEMORY;
    const auto [plugin, result] = init_case(L"game_code_no_memory", 0);
    hook_mode = HOOK_NORMAL;
    Expect(groups_in(plugin, result, 1, HALF_SITE, REFUSAL_NO_MEMORY)
               && row_sites_are("applied", "checked (check only)",
                                [](const Site& site) -> const char* {
                                  if (site.label == LABEL_HALF_ENTRY) return "skipped (NO_MEMORY)";
                                  return (site.label == LABEL_SPRITE_ROWS) ? "skipped (GROUP)" : nullptr;
                                })
               && !Logged("game code stubs") && near_code_used == used_before,
           "group: no code memory, with the gap or without, takes the sprite group out and leaves the call sites "
           "checked; the rewrites in place are in and the row with them");
  }
  {
    write_ini(true, true);
    const uintptr_t memory = next_code();
    const size_t used_before = near_code_used;
    failing_code_calls = 1;
    const auto [plugin, result] = init_case(L"game_code_no_gap", 0);
    Expect(result == 0 && failing_code_calls == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
               && rows_stub_is_in(stubs_at(memory, 0)) && logged_line(stubs_line(stubs_at(memory, 0)))
               && near_code_used - used_before == stubs_bytes + MATHS_SLOTS_BYTES,
           "row: no code memory for the gap puts the stubs in without it");
  }
  {
    write_ini(true, false);
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(L"game_code_value_0", 0);
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
               && logged_line(site_line(HALF_SITE, "checked (value 0)"))
               && logged_line(site_line(ROWS_SITE, "checked (value 0)"))
               && logged_line(site_line(SITES[CALL_SITES[0].label], "checked (value 0)"))
               && logged_line(site_line(SITES[CODE_PATCHES[0].label], "checked (value 0)"))
               && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1
               && holds_game_bytes(SITES[CODE_PATCHES[0].label]) && Logged("sprites off, game code on")
               && !Logged("game code stubs") && near_code_used == used_before && holds_game_bytes(HALF_SITE)
               && holds_game_bytes(ROWS_SITE),
           "row: the value key 0 leaves the row in with nothing written or taken");
    if (plugin.game_started != nullptr) {
      *at(ROWS_RANGE.lo) ^= 1;
      plugin.game_started(&api);
      *at(ROWS_RANGE.lo) ^= 1;
      // The sites in: the check sites behind the rewrites in place, which are only ever compared.
      Expect(plugin.block->rows_changed.load() == 0 && logged_line(started_line(code_check_sites))
                 && !Logged("changed after we patched it"),
             "game start: with nothing written the held ranges are not looked at again");
    }
  }
  {
    write_ini(false, true);
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(L"game_code_key_0", 0);
    Expect(result == 0 && rows_are(plugin, 0, GAME_CODE, 0) && logged_line(site_line(HALF_SITE, "skipped (OFF)"))
               && logged_line(site_line(ROWS_SITE, "skipped (OFF)")) && Logged("sprites off, game code off")
               && !Logged("groups in") && near_code_used == used_before && holds_game_bytes(HALF_SITE)
               && holds_game_bytes(ROWS_SITE)
               && logged_count("renodx_attila64: scenery sort: off (the game code row is out)") == 1,
           "row: the install key 0 leaves the row out, and out of the rows tried, with no line for its groups and "
           "one line for the list sort");
    // G-14: a held range apart from its site (no row of the table has one yet) is compared whole, with the site
    // written or not; a range around its site is not, once the site is written. The image holds the game's bytes.
    HeldRange apart = HALF_RANGE;
    apart.label = LABEL_SPRITE_ROWS;
    apart.span_hash = apart.whole_hash;
    HeldRange around = HALF_RANGE;
    around.span_hash = around.whole_hash;
    const bool apart_unchanged = HeldRangeUnchanged(apart, false) && HeldRangeUnchanged(apart, true);
    *at(HALF_RANGE.hi - 1) ^= 1;
    const bool apart_changed = !HeldRangeUnchanged(apart, false) && !HeldRangeUnchanged(apart, true);
    *at(HALF_RANGE.hi - 1) ^= 1;
    Expect(apart_unchanged && apart_changed && HeldRangeUnchanged(around, false) && !HeldRangeUnchanged(around, true),
           "held: a range apart from its site is hashed whole whether the site is written or not, and a changed byte "
           "is seen both ways; a range around its site is hashed without the site's bytes once that is written");
  }
  {
    // Code memory the loader mapped without write access: opened for the copy, closed again.
    write_ini(true, true);
    const uintptr_t memory = next_code();
    const uintptr_t stubs = stubs_at(memory, game_code::LEAD_GAP_BYTES);
    DWORD before = 0;
    VirtualProtect(at(memory), game_code::LEAD_GAP_BYTES + stubs_bytes, PAGE_EXECUTE_READ, &before);
    const auto [plugin, result] = init_case(L"game_code_read_only", 0);
    MEMORY_BASIC_INFORMATION page = {};
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && rows_stub_is_in(stubs)
               && VirtualQuery(at(stubs), &page, sizeof(page)) != 0 && page.Protect == PAGE_EXECUTE_READ
               && !Logged("stays writable"),
           "row: code memory without write access: the stubs are in, the access as it was");
    VirtualProtect(at(memory), game_code::LEAD_GAP_BYTES + stubs_bytes, before, &before);
  }

  // The scenery list sort's windows (list_sort.hpp ENTRIES) through the DLL's init. With their own value key 0
  // (write_ini) the cases above left them checked.
  std::printf("  the scenery sort's windows\n");
  {
    constexpr size_t WINDOWS = list_sort::WINDOW_COUNT;
    // Every window's site has the line `words_of(site)` once, and holds our bytes exactly when that says `applied`.
    const auto windows_say = [&](const auto& words_of) {
      return std::ranges::all_of(list_sort::WINDOW_LABELS, [&](SiteLabel label) {
        const Site& site = SITES[label];
        const std::string_view words = words_of(site);
        return logged_count(site_line(site, words.data())) == 1 && holds_game_bytes(site) != (words == "applied");
      });
    };
    const auto sort_line = [](size_t written) {
      return "renodx_attila64: scenery sort: " + std::to_string(written) + " of " + std::to_string(WINDOWS) + " windows";
    };
    const auto lines_with = [](const char* text) {
      const std::shared_lock lock(log_mutex);
      return std::ranges::count_if(log_lines,
                                   [text](const std::string& line) { return line.find(text) != std::string::npos; });
    };
    // Whether 16 bytes are a written window: call qword [rip + disp32] that reads the 8 bytes at +8, then a jmp
    // short to +16.
    const auto window_decodes = [](const uint8_t* bytes) {
      int32_t displacement = 0;
      std::memcpy(&displacement, bytes + 2, sizeof(displacement));
      return bytes[0] == 0xff && bytes[1] == 0x15 && 6 + displacement == 8 && bytes[6] == 0xeb
             && 8 + static_cast<int8_t>(bytes[7]) == 16;
    };
    // Each window's two game functions, and its pair's number in the windows' order (LIST_LOOP_FAKES): the first
    // windows share one pair, each of the others has its own.
    std::array<list_sort::WindowTargets, WINDOWS> targets = {};
    std::array<size_t, WINDOWS> pair_of = {};
    size_t pairs = 0;
    for (size_t window = 0; window < WINDOWS; ++window) {
      targets[window] = list_sort::TargetsOf(SITES[list_sort::WINDOW_LABELS[window]]);
      const auto first_with = static_cast<size_t>(
          std::ranges::find(targets, targets[window].loop, &list_sort::WindowTargets::loop) - targets.begin());
      pair_of[window] = pair_of[first_with];
      if (first_with == window) {
        pair_of[window] = pairs;
        ++pairs;
      }
    }
    const auto shared_pair_windows = static_cast<size_t>(std::ranges::count(pair_of, size_t{0}));
    const auto lone_window = static_cast<size_t>(std::ranges::find(pair_of, size_t{1}) - pair_of.begin());
    Expect(pairs == LIST_LOOP_FAKES.size() && shared_pair_windows == 4 && lone_window < WINDOWS,
           "scenery sort: the windows call four pairs of game functions, the first four windows one of them");
    if (pairs != LIST_LOOP_FAKES.size() || lone_window >= WINDOWS) {
      std::printf("FAIL: %d checks, %d failure(s)\n", checks, failures);
      return 1;
    }
    const Site& shared_site = SITES[list_sort::WINDOW_LABELS[0]];
    const Site& lone_site = SITES[list_sort::WINDOW_LABELS[lone_window]];

    {
      write_ini(true, true);
      const auto [plugin, result] = init_case(L"sort_key_0", 0);
      Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                 && windows_say([](const Site&) { return "checked (value 0)"; })
                 && logged_count("renodx_attila64: scenery sort: switched off") == 1 && lines_with("scenery sort") == 1
                 && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1,
             "scenery sort (T-D1, T-G1): with its key 0 the sort is off: every window checked and the game's, every "
             "group in, one line");
      if (plugin.game_started != nullptr) {
        Expect(!changed_at_start(plugin, GAME_CODE, targets[0].loop + 0x40) && logged_line(started_line(code_sites)),
               "scenery sort (T-G1): with no window written, game start does not look at the windows' functions");
      }

      // The mask rule (patcher.hpp HeldRangeUnchanged) on tables of the test's own (the generated ones hold one
      // start's recorded shapes): one region over the first 15 bytes of a window's function, which may be the game's, or a hook's
      // jmp rel32 over the first five, or a sort's mov rax, imm64; jmp rax; int3 x3 over all of them.
      HeldRange masked = *std::ranges::find(HELD_RANGES, true, &HeldRange::masked);
      constexpr size_t REGION_BYTES = 15;
      std::array<uint8_t, REGION_BYTES> game_entry = {};
      std::memcpy(game_entry.data(), at(masked.lo), game_entry.size());
      std::array<HeldMaskAlternative, 3> alternatives = {};
      std::ranges::copy(game_entry, alternatives[0].bytes.begin());
      alternatives[1] = alternatives[0];
      alternatives[1].bytes[0] = 0xe9;
      alternatives[1].wild_bits = 0x001e;
      alternatives[2] = {.bytes = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0, 0xcc, 0xcc, 0xcc},
                         .wild_bits = 0x03fc};
      const std::array<HeldMaskRegion, 1> regions = {
          {{.offset = 0, .length = REGION_BYTES, .alternative_first = 0, .alternative_count = 3}}};
      masked.mask_first = 0;
      masked.mask_count = 1;
      masked.whole_hash = 0xcbf29ce484222325;
      for (uint32_t address = masked.lo + REGION_BYTES; address < masked.hi; ++address) {
        masked.whole_hash = (masked.whole_hash ^ *at(address)) * 0x100000001b3;
      }
      masked.span_hash = masked.whole_hash;
      // The range with `entry` over the region, at an install and at a game start; the game's bytes go back.
      const auto unchanged_with = [&](const std::array<uint8_t, REGION_BYTES>& entry) {
        std::memcpy(at(masked.lo), entry.data(), entry.size());
        const bool unchanged = HeldRangeUnchanged(masked, false, regions, alternatives)
                               && HeldRangeUnchanged(masked, true, regions, alternatives);
        std::memcpy(at(masked.lo), game_entry.data(), game_entry.size());
        return unchanged;
      };
      auto hook_entry = game_entry;
      std::ranges::copy(std::array<uint8_t, 5>{0xe9, 0x11, 0x22, 0x33, 0x44}, hook_entry.begin());
      const std::array<uint8_t, REGION_BYTES> sort_entry = {0x48, 0xb8, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66,
                                                            0x77, 0x88, 0xff, 0xe0, 0xcc, 0xcc, 0xcc};
      auto hook_then_sort = sort_entry;
      std::ranges::copy_n(hook_entry.begin(), 5, hook_then_sort.begin());
      auto game_then_sort = sort_entry;
      std::ranges::copy_n(game_entry.begin(), 5, game_then_sort.begin());
      auto hook_other_opcode = hook_entry;
      hook_other_opcode[0] = 0xe8;
      auto sort_other_byte = sort_entry;
      sort_other_byte[10] = 0xfe;
      Expect(unchanged_with(game_entry) && unchanged_with(hook_entry) && unchanged_with(sort_entry),
             "mask (T-G4): a region holds the game's bytes or one party's shape whole, with any address in it");
      Expect(!unchanged_with(hook_then_sort) && !unchanged_with(game_then_sort),
             "mask: a region with one shape's start and another's end is refused");
      Expect(!unchanged_with(hook_other_opcode) && !unchanged_with(sort_other_byte),
             "mask: a shape with one fixed byte changed is refused");
      *at(masked.lo + REGION_BYTES) ^= 1;
      const bool outside_seen = !HeldRangeUnchanged(masked, false, regions, alternatives);
      *at(masked.lo + REGION_BYTES) ^= 1;
      Expect(outside_seen, "mask: a changed byte right behind a region is seen");

      // The record of a region that holds none of its alternatives (LogChangedMaskRegions): one line with the bytes
      // found, none for a region that holds one.
      const auto region_lines = [&](const std::array<uint8_t, REGION_BYTES>& entry) {
        {
          const std::scoped_lock lock(log_mutex);
          log_lines.clear();
        }
        std::memcpy(at(masked.lo), entry.data(), entry.size());
        LogChangedMaskRegions(api, masked, regions, alternatives);
        std::memcpy(at(masked.lo), game_entry.data(), game_entry.size());
        const std::shared_lock lock(log_mutex);
        return log_lines;
      };
      char region_line[160];
      std::snprintf(region_line, sizeof(region_line),
                    "renodx_attila64: scenery sort: %s held region at %#x: 48 b8 11 22 33 44 55 66 77 88 fe e0 cc cc cc",
                    LABEL_WORDS[masked.label], masked.lo);
      Expect(region_lines(game_entry).empty() && region_lines(sort_entry).empty()
                 && region_lines(sort_other_byte) == std::vector<std::string>{region_line},
             "mask: a region that holds no shape is logged once with its bytes, one that holds a shape is not");
    }
    {
      // Another party's hooks at the entry of every window's two game functions before the DLL loads, the sort's key
      // on: a jmp rel32 at the shared pair's, a mov rax, imm64; jmp rax over the first 15 bytes of each other loop.
      // The mask tables hold the loader's recorded shape for the shared pair's two entries, that jump, and none for
      // the other loops: the shared pair's windows are written; each other window's group is out and keeps the
      // game's calls, and no region is named (a range without a region has none to name).
      sort_ini(true, L"1");
      for (size_t window = 0; window < WINDOWS; ++window) {
        if (pair_of[window] == 0) {
          also_written.emplace_back(targets[window].loop, std::vector<uint8_t>{0xe9, 0x11, 0x22, 0x33, 0x44});
          also_written.emplace_back(targets[window].final_pass, std::vector<uint8_t>{0xe9, 0x55, 0x66, 0x77, 0x08});
        } else {
          also_written.emplace_back(targets[window].loop,
                                    std::vector<uint8_t>{0x48, 0xb8, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66,
                                                         0x77, 0x88, 0xff, 0xe0, 0xcc, 0xcc, 0xcc});
        }
      }
      const auto [plugin, result] = init_case(L"sort_entries_hooked", 0);
      Expect(groups_in(plugin, result, WINDOWS - shared_pair_windows, lone_site, REFUSAL_HELD)
                 && windows_say([&](const Site& site) {
                      return (list_sort::TargetsOf(site).loop == targets[0].loop) ? "applied" : "skipped (HELD)";
                    })
                 && logged_count(sort_line(shared_pair_windows)) == 1 && lines_with("held region") == 0
                 && *at(targets[0].loop) == 0xe9,
             "scenery sort (T-G4, recorded shapes): the loader's jump at the shared pair's two entries is accepted "
             "and its four windows are written; a hook at another loop's entry, which has no recorded shape, takes "
             "that window out");
      if (plugin.game_started != nullptr) {
        plugin.game_started(&api);
        Expect(plugin.block->rows_changed.load() == 0 && !Logged("changed after we patched it"),
               "game start: the written windows' functions under the recorded jump are unchanged");
      }
    }
    // The recorded shape's mismatches at the shared pair: a call rel32 where the shape has the jump, at the loop's
    // entry; the jump with another byte behind it than the game's, at the final pass's. The region holds none of
    // its alternatives: every window of the pair is out, each with one line of the bytes found, and the others are
    // written.
    for (const auto& [folder, hooked, hook] :
         {std::tuple<const wchar_t*, uintptr_t, std::vector<uint8_t>>{
              L"sort_shape_opcode", targets[0].loop, std::vector<uint8_t>{0xe8, 0x11, 0x22, 0x33, 0x44}},
          std::tuple<const wchar_t*, uintptr_t, std::vector<uint8_t>>{
              L"sort_shape_tail", targets[0].final_pass,
              std::vector<uint8_t>{0xe9, 0x11, 0x22, 0x33, 0x44,
                                   static_cast<uint8_t>(*at(targets[0].final_pass + 5) ^ 1)}}}) {
      sort_ini(true, L"1");
      also_written.emplace_back(hooked, hook);
      const auto [plugin, result] = init_case(folder, 0);
      Expect(groups_in(plugin, result, shared_pair_windows, shared_site, REFUSAL_HELD)
                 && windows_say([&](const Site& site) {
                      return (list_sort::TargetsOf(site).loop == targets[0].loop) ? "skipped (HELD)" : "applied";
                    })
                 && logged_count(sort_line(WINDOWS - shared_pair_windows)) == 1
                 && lines_with("held region at") == static_cast<ptrdiff_t>(shared_pair_windows),
             "scenery sort (recorded shapes): a hook of another shape at an entry of the shared pair takes its four "
             "windows out, each with one line of the region's bytes; the other three are written");
    }
    {
      // T-G1: a changed byte of a window's game function takes that window's group out with the sort off too.
      write_ini(true, true);
      const auto [plugin, result] = init_case(L"sort_held_key_0", targets[lone_window].loop + 0x40);
      Expect(groups_in(plugin, result, 1, lone_site, REFUSAL_HELD) && windows_say([&](const Site& site) {
               return (&site == &lone_site) ? "skipped (HELD)" : "checked (value 0)";
             }),
             "scenery sort (T-G1): with the sort off a changed byte of a window's function still takes its group "
             "out, alone");
    }
    {
      // No key (OBJECT_LIST_SORT_DEFAULT): the sort is on.
      sort_ini(true, nullptr);
      const auto [plugin, result] = init_case(L"sort_key_absent", 0);
      Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                 && windows_say([](const Site&) { return "applied"; }) && logged_count(sort_line(WINDOWS)) == 1
                 && lines_with("scenery sort") == 1
                 && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1,
             "scenery sort: without its key the sort is on, as with the key 1: every window written, one line");
    }
    // The key's text as GetPrivateProfileIntW reads it (plugin_block.h INI_OBJECT_LIST_SORT): text that is no number
    // is 0, the sort off; an empty value is read as no key, the sort on.
    for (const auto& [folder, sort_value, on] :
         {std::tuple<const wchar_t*, const wchar_t*, bool>{L"sort_key_text", L"on", false},
          std::tuple<const wchar_t*, const wchar_t*, bool>{L"sort_key_empty", L"", true}}) {
      sort_ini(true, sort_value);
      const auto [plugin, result] = init_case(folder, 0);
      Expect(result == 0 && windows_say([on](const Site&) { return (on ? "applied" : "checked (value 0)"); })
                 && logged_count((on ? sort_line(WINDOWS) : "renodx_attila64: scenery sort: switched off")) == 1
                 && lines_with("scenery sort") == 1,
             "scenery sort: the key's text: no number is 0 (off), an empty value is no key (on)");
    }
    {
      sort_ini(false, L"1");
      const auto [plugin, result] = init_case(L"sort_row_value_0", 0);
      Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                 && windows_say([](const Site&) { return "checked (value 0)"; })
                 && logged_count("renodx_attila64: scenery sort: off (the game code row is off)") == 1
                 && lines_with("scenery sort") == 1,
             "scenery sort (T-G1): with the row's value key 0 no window is written, whatever the sort's own key, and "
             "one line says the sort is off");
    }
    // The test arm's key without the sort (its own key 0, or the row's value key 0): no census, the
    // windows as without the arm.
    for (const auto& [folder, stubs_wanted, sort_value] :
         {std::tuple<const wchar_t*, bool, const wchar_t*>{L"sort_census_sort_key_0", true, L"0"},
          std::tuple<const wchar_t*, bool, const wchar_t*>{L"sort_census_row_value_0", false, L"1"}}) {
      sort_ini(stubs_wanted, sort_value);
      WritePrivateProfileStringW(INI_SECTION, INI_SORT_CENSUS, L"1", ini_path.c_str());
      const auto [plugin, result] = init_case(folder, 0);
      Expect(result == 0 && windows_say([](const Site&) { return "checked (value 0)"; })
                 && lines_with("scenery sort census") == 0
                 && logged_count("renodx_attila64: scenery sort: switched off") == (stubs_wanted ? 1 : 0)
                 && logged_count("renodx_attila64: scenery sort: off (the game code row is off)")
                        == (stubs_wanted ? 0 : 1),
             "scenery sort census: the test arm's key does nothing without the sort's two value keys");
    }
    {
      // The windows that hold another party's sort (list_sort.hpp OtherSortAt), with a stand-in for that party: a
      // module named perffix64.dll (a copy of the plugin's DLL, mapped without its imports), a page of code outside
      // every module, and the fake loader's code near the game for a rel32. The three windows of a pair of their
      // own get that party's shapes before the DLL loads.
      const std::wstring stand_in_dir = cases_dir + L"\\perffix_stand_in";
      CreateDirectoryW(stand_in_dir.c_str(), nullptr);
      const std::wstring stand_in_path = stand_in_dir + L"\\perffix64.dll";
      Expect(CopyFileW(argv[1], stand_in_path.c_str(), FALSE) != FALSE, "a stand-in for PerfFix's module");
      const HMODULE stand_in = LoadLibraryExW(stand_in_path.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
      uintptr_t stand_in_code = 0;
      if (stand_in != nullptr) {
        stand_in_code = reinterpret_cast<uintptr_t>(GetProcAddress(stand_in, "attila64_plugin_init"));
      }
      auto* const relay = static_cast<uint8_t*>(
          VirtualAlloc(nullptr, PAGE_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
      auto* const no_code =
          static_cast<uint8_t*>(VirtualAlloc(nullptr, PAGE_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
      const auto other_module_code = reinterpret_cast<uintptr_t>(
          GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetCurrentProcessId"));
      const uintptr_t near_code = next_code();
      Expect(stand_in_code != 0 && relay != nullptr && no_code != nullptr && other_module_code != 0 && near_code != 0
                 && GetModuleHandleW(L"perffix64.dll") == stand_in,
             "scenery sort: a stand-in for PerfFix's module, code outside every module, memory that is no code");
      std::array<const Site*, 3> lone_sites = {};
      for (size_t window = 0, lone = 0; window < WINDOWS; ++window) {
        if (pair_of[window] == 0) continue;
        lone_sites[lone] = &SITES[list_sort::WINDOW_LABELS[window]];
        ++lone;
      }
      // call (0x15) or jmp (0x25) qword [rip + 2]; jmp short +8; the address.
      // (`displacement` other than 2: the same bytes with an address that is not the window's last 8 bytes.)
      const auto through_own_address = [](uint8_t opcode, uintptr_t target, int32_t displacement = 2) {
        std::vector<uint8_t> bytes = {0xff, opcode, 0x02, 0x00, 0x00, 0x00, 0xeb, 0x08, 0, 0, 0, 0, 0, 0, 0, 0};
        std::memcpy(bytes.data() + 2, &displacement, sizeof(displacement));
        std::memcpy(bytes.data() + 8, &target, sizeof(target));
        return bytes;
      };
      // `load` (mov r64, imm64's two bytes: 48 b8 is rax, 49 b9 is r9), the target, `then` (ff d0 is call rax,
      // ff e0 jmp rax, 41 ff d1 call r9, 41 ff e1 jmp r9); then the game's bytes.
      const auto through_register = [](const Site& site, std::array<uint8_t, 2> load, uintptr_t target,
                                       std::initializer_list<uint8_t> then) {
        std::vector<uint8_t> bytes(site.window.begin() + SITE_MARGIN, site.window.begin() + SITE_MARGIN + site.length);
        std::ranges::copy(load, bytes.begin());
        std::memcpy(bytes.data() + load.size(), &target, sizeof(target));
        std::ranges::copy(then, bytes.begin() + load.size() + sizeof(target));
        return bytes;
      };
      // The game's window with the rel32 of the call at `call_at` pointing at `target`.
      const auto game_call_to = [](const Site& site, size_t call_at, uintptr_t target) {
        std::vector<uint8_t> bytes(site.window.begin() + SITE_MARGIN, site.window.begin() + SITE_MARGIN + site.length);
        const auto displacement = static_cast<int32_t>(target - (site.address + call_at + 5));
        std::memcpy(bytes.data() + call_at + 1, &displacement, sizeof(displacement));
        return bytes;
      };
      using LoneWindows = std::array<std::vector<uint8_t>, 3>;
      const auto write_lone = [&](const LoneWindows& windows) {
        for (size_t lone = 0; lone < lone_sites.size(); ++lone) {
          also_written.emplace_back(lone_sites[lone]->address, windows[lone]);
        }
      };
      // Each lone window has the line `words` once and still holds `windows`' bytes; each window of the shared pair
      // has `shared_words` once and holds our bytes exactly when that says `applied`.
      const auto windows_are = [&](const LoneWindows& windows, const char* words, std::string_view shared_words) {
        bool held = true;
        for (size_t lone = 0; lone < lone_sites.size(); ++lone) {
          held = held && logged_count(site_line(*lone_sites[lone], words)) == 1
                 && std::memcmp(at(lone_sites[lone]->address), windows[lone].data(), windows[lone].size()) == 0;
        }
        for (size_t window = 0; window < WINDOWS; ++window) {
          const Site& site = SITES[list_sort::WINDOW_LABELS[window]];
          if (pair_of[window] != 0) continue;
          held = held && logged_count(site_line(site, shared_words.data())) == 1
                 && holds_game_bytes(site) != (shared_words == "applied");
        }
        return held;
      };
      const LoneWindows others_sorts = {through_own_address(0x15, reinterpret_cast<uintptr_t>(relay)),
                                        through_own_address(0x25, stand_in_code),
                                        game_call_to(*lone_sites[2], 0, near_code)};
      constexpr const char* KEPT_WORDS = "checked (another party's sort kept)";
      {
        // No key, the sort's default: a player's start beside PerfFix.
        sort_ini(true, nullptr);
        write_lone(others_sorts);
        const auto [plugin, result] = init_case(L"sort_others_sort", 0);
        Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                   && windows_are(others_sorts, KEPT_WORDS, "applied")
                   && logged_count("renodx_attila64: scenery sort: 4 of 7 windows, 3 left to another party's sort") == 1
                   && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1
                   && lines_with(": another party's sort") == 3 && lines_with("code outside every module") == 2
                   && lines_with(" in perffix64.dll, ") == 1 && lines_with(" holds ") == 0,
               "scenery sort (stand-aside): a window whose first instruction leaves the game for code outside every "
               "module or for PerfFix's module, with that module loaded, is left to that party: nothing written "
               "there, its group in, the other four written");
        if (plugin.game_started != nullptr) {
          plugin.game_started(&api);
          Expect(plugin.block->rows_changed.load() == 0
                     && logged_line(started_line(code_sites + shared_pair_windows)),
                 "game start: the windows left to another party's sort are not looked at");
        }
      }
      {
        // The sort's key 0, and the second shape: the game's first call still there, its second call gone to
        // that party.
        write_ini(true, true);
        LoneWindows second_call = others_sorts;
        second_call[0] =
            game_call_to(*lone_sites[0], list_sort::WINDOW_BYTES - list_sort::WINDOW_CALL_BYTES, near_code);
        second_call[1] = through_register(*lone_sites[1], {0x48, 0xb8}, stand_in_code, {0xff, 0xd0});
        second_call[2] =
            through_register(*lone_sites[2], {0x49, 0xb9}, reinterpret_cast<uintptr_t>(relay), {0x41, 0xff, 0xe1});
        write_lone(second_call);
        const auto [plugin, result] = init_case(L"sort_others_sort_key_0", 0);
        Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                   && windows_are(second_call, KEPT_WORDS, "checked (value 0)")
                   && logged_count("renodx_attila64: scenery sort: switched off") == 1
                   && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1
                   && lines_with("its second call goes to") == 1
                   && lines_with("its first instruction loads the address its second goes to") == 2
                   && lines_with(": another party's sort") == 3,
               "scenery sort (stand-aside): with the sort off the windows another party's sort holds are still "
               "named and their groups in; the shapes of a second call and of a call or jmp through a register");
      }
      {
        // No other party's: the address is the game's own code, memory that is no code, or code of a module that
        // is not PerfFix's. The windows' refusal stands, each with a line of the bytes found.
        sort_ini(true, L"1");
        const LoneWindows unknown = {
            through_own_address(0x15, targets[0].loop),
            through_register(*lone_sites[1], {0x48, 0xb8}, reinterpret_cast<uintptr_t>(no_code), {0xff, 0xd0}),
            through_own_address(0x25, other_module_code)};
        write_lone(unknown);
        const auto [plugin, result] = init_case(L"sort_unknown_code", 0);
        Expect(groups_in(plugin, result, lone_sites.size(), *lone_sites[0], REFUSAL_DIFFERS)
                   && windows_are(unknown, "skipped (DIFFERS)", "applied") && logged_count(sort_line(4)) == 1
                   && lines_with(": unknown code") == 3 && lines_with(" in the game, ") == 1
                   && lines_with(" in memory that is no code, ") == 1 && lines_with(" holds ff ") == 2
                   && lines_with(" holds 48 b8 ") == 1,
               "scenery sort (stand-aside): a window that goes to the game's own code, to memory that is no code or "
               "to another module's code is unknown code: skipped (DIFFERS), its bytes in the log");
      }
      {
        // A changed byte behind the window: more than the window is not the game's.
        sort_ini(true, L"1");
        const uintptr_t behind = lone_sites[0]->address + lone_sites[0]->length + 3;
        also_changed.push_back(static_cast<uint32_t>(behind));
        also_written.emplace_back(lone_sites[0]->address, others_sorts[0]);
        const auto [plugin, result] = init_case(L"sort_others_sort_margin", 0);
        *at(behind) ^= 1;
        Expect(groups_in(plugin, result, 1, *lone_sites[0], REFUSAL_DIFFERS)
                   && logged_count(site_line(*lone_sites[0], "skipped (DIFFERS)")) == 1
                   && logged_count(sort_line(WINDOWS - 1)) == 1
                   && lines_with("the bytes around it are not the game's either") == 1,
               "scenery sort (stand-aside): another party's shape with a changed byte behind the window is unknown "
               "code");
      }
      {
        // A loaded address the next instruction does not go through: call rcx behind mov rax, jmp rax behind mov r9,
        // call r8 behind mov rax. No branch is read, whatever the address.
        sort_ini(true, L"1");
        const LoneWindows other_register = {
            through_register(*lone_sites[0], {0x48, 0xb8}, reinterpret_cast<uintptr_t>(relay), {0xff, 0xd1}),
            through_register(*lone_sites[1], {0x49, 0xb9}, stand_in_code, {0xff, 0xe0}),
            through_register(*lone_sites[2], {0x48, 0xb8}, reinterpret_cast<uintptr_t>(relay), {0x41, 0xff, 0xd0})};
        write_lone(other_register);
        const auto [plugin, result] = init_case(L"sort_other_register", 0);
        Expect(groups_in(plugin, result, lone_sites.size(), *lone_sites[0], REFUSAL_DIFFERS)
                   && windows_are(other_register, "skipped (DIFFERS)", "applied") && logged_count(sort_line(4)) == 1
                   && lines_with("no branch read to 0 in nothing, perffix64 loaded: unknown code") == 3
                   && lines_with(" holds 48 b8 ") == 2 && lines_with(" holds 49 b9 ") == 1,
               "scenery sort (stand-aside): an address loaded into one register and a call or jmp through another "
               "is unknown code");
      }
      {
        // A call or jmp through an address that is not inside the window: far behind it, before it, and one byte
        // past its end. Nothing outside the window is read.
        sort_ini(true, L"1");
        const LoneWindows far_address = {through_own_address(0x15, reinterpret_cast<uintptr_t>(relay), 0x100),
                                         through_own_address(0x25, stand_in_code, -8),
                                         through_own_address(0x15, reinterpret_cast<uintptr_t>(relay), 3)};
        write_lone(far_address);
        const auto [plugin, result] = init_case(L"sort_far_address", 0);
        Expect(groups_in(plugin, result, lone_sites.size(), *lone_sites[0], REFUSAL_DIFFERS)
                   && windows_are(far_address, "skipped (DIFFERS)", "applied") && logged_count(sort_line(4)) == 1
                   && lines_with("no branch read to 0 in nothing, perffix64 loaded: unknown code") == 3
                   && lines_with(" holds ff ") == 3,
               "scenery sort (stand-aside): a call or jmp through an address outside the window is unknown code");
      }
      {
        // A census start beside another party's sorts, with the other forms of the shapes (a jmp rel32, a jmp
        // through rax, a call through r9): the four windows of the shared pair get census entries, the three stay
        // that party's. 10,000 lists of 40 keys that all differ through the four: the line counts none at the three.
        sort_ini(true, L"1");
        WritePrivateProfileStringW(INI_SECTION, INI_SORT_CENSUS, L"1", ini_path.c_str());
        LoneWindows other_forms = {
            game_call_to(*lone_sites[0], 0, near_code),
            through_register(*lone_sites[1], {0x48, 0xb8}, stand_in_code, {0xff, 0xe0}),
            through_register(*lone_sites[2], {0x49, 0xb9}, reinterpret_cast<uintptr_t>(relay), {0x41, 0xff, 0xd1})};
        other_forms[0][0] = 0xe9;
        write_lone(other_forms);
        const auto [plugin, result] = init_case(L"sort_census_others_sort", 0);
        const bool census_beside_others =
            result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && windows_are(other_forms, KEPT_WORDS, "applied")
            && logged_count("renodx_attila64: scenery sort: 4 of 7 windows, 3 left to another party's sort") == 1
            && lines_with("scenery sort census: on (") == 1 && lines_with("its first instruction goes to") == 1
            && lines_with("its first instruction loads the address its second goes to") == 2
            && lines_with(": another party's sort") == 3;
        std::array<SceneryInstance, 40> items;
        for (size_t index = 0; index < items.size(); ++index) {
          items[index].key = (index + 1) * 0x9e3779b97f4a7c15;
        }
        // Every window's own functions are stand-ins, the three's too: an entry that counted for another window
        // (control M17b) would call them.
        for (const list_sort::WindowTargets& target : targets) {
          WriteJump(target.loop, reinterpret_cast<void*>(&SortingListLoop<0>));
          WriteJump(target.final_pass, reinterpret_cast<void*>(&IdleListFinal));
        }
        std::string census_line = "renodx_attila64: scenery sort census at 10000 lists: ";
        for (size_t window = 0; window < WINDOWS; ++window) {
          const Site& site = SITES[list_sort::WINDOW_LABELS[window]];
          if (pair_of[window] == 0) {
            list_sort::ListSortFn entry = nullptr;
            std::memcpy(&entry, at(site.address) + 8, sizeof(entry));
            for (size_t number = 0; number < 10'000 / shared_pair_windows; ++number) {
              std::array<void*, 40> list;
              for (size_t index = 0; index < list.size(); ++index) {
                list[index] = &items[index];
              }
              entry(list.data(), list.data() + list.size(), 0x5a17);
            }
          }
          char words[160];
          std::snprintf(words, sizeof(words), "%#x %zu lists, 0 with ties, 0 D_key, 0 D_tie, orig stable %s%s",
                        site.address, ((pair_of[window] == 0) ? (10'000 / shared_pair_windows) : 0),
                        ((pair_of[window] == 0) ? "yes" : "n/a"), ((window + 1 < WINDOWS) ? "; " : ""));
          census_line += words;
        }
        census_line += " | n<=32 0, in-order 0, radix 10000, packed 0, pair 10000, largest n 40";
        Expect(census_beside_others && logged_count(census_line) == 1,
               "scenery sort census (stand-aside): with the test arm's key the windows left to another party's sort "
               "stay that party's and count no list (orig stable n/a), the other four count theirs");
      }
      if (stand_in != nullptr) {
        FreeLibrary(stand_in);
      }
      {
        // The same shapes without a module named perffix64.dll: nobody known to sort these lists is there.
        sort_ini(true, L"1");
        write_lone(others_sorts);
        const auto [plugin, result] = init_case(L"sort_others_sort_no_module", 0);
        Expect(GetModuleHandleW(L"perffix64.dll") == nullptr
                   && groups_in(plugin, result, lone_sites.size(), *lone_sites[0], REFUSAL_DIFFERS)
                   && windows_are(others_sorts, "skipped (DIFFERS)", "applied") && logged_count(sort_line(4)) == 1
                   && lines_with("perffix64 not loaded: unknown code") == 3,
               "scenery sort (stand-aside): without PerfFix's module the same windows are unknown code");
      }
      {
        // PerfFix known by his mutex alone (no module of that name): init's one answer, so the windows whose branch
        // goes to code outside every module are left to that party as with his module (the sound guard's sites in
        // the same kind of start: sound_other_mutex_only).
        const HANDLE his_mutex = perffix_mutex();
        sort_ini(true, L"1");
        const LoneWindows relays = {
            through_own_address(0x15, reinterpret_cast<uintptr_t>(relay)), game_call_to(*lone_sites[1], 0, near_code),
            through_register(*lone_sites[2], {0x49, 0xb9}, reinterpret_cast<uintptr_t>(relay), {0x41, 0xff, 0xe1})};
        write_lone(relays);
        const auto [plugin, result] = init_case(L"sort_others_sort_mutex_only", 0);
        Expect(his_mutex != nullptr && GetModuleHandleW(L"perffix64.dll") == nullptr && result == 0
                   && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && windows_are(relays, KEPT_WORDS, "applied")
                   && logged_count("renodx_attila64: scenery sort: 4 of 7 windows, 3 left to another party's sort") == 1
                   && lines_with("in code outside every module, perffix64 loaded: another party's sort") == 3
                   && lines_with(" holds ") == 0,
               "scenery sort (stand-aside): with PerfFix known by his mutex alone the windows that go to code outside "
               "every module are left to that party, as with his module");
        if (his_mutex != nullptr) {
          CloseHandle(his_mutex);
        }
      }
    }
    // Each window's sort entry as an offset in the DLL (every case loads a copy of its own), from the case below.
    std::array<uintptr_t, WINDOWS> sort_entry_offsets = {};
    {
      sort_ini(true, L"1");
      const auto [plugin, result] = init_case(L"sort_on", 0);
      Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                 && windows_say([](const Site&) { return "applied"; }) && logged_count(sort_line(WINDOWS)) == 1
                 && lines_with("scenery sort") == 1
                 && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1,
             "scenery sort: with the sort's key 1 (and the row's on) every window is written, one line");

      // T-B1: each written window read back, its last 8 bytes an address in the DLL's code that no window of
      // another pair has (the linker may fold the entries of one pair's windows into one: the same code).
      MEMORY_BASIC_INFORMATION init_code = {};
      VirtualQuery(reinterpret_cast<const void*>(plugin.init), &init_code, sizeof(init_code));
      std::array<uintptr_t, WINDOWS> entries = {};
      bool windows_decode = true;
      for (size_t window = 0; window < WINDOWS; ++window) {
        const uint8_t* written = at(SITES[list_sort::WINDOW_LABELS[window]].address);
        std::memcpy(&entries[window], written + 8, sizeof(entries[window]));
        sort_entry_offsets[window] = entries[window] - reinterpret_cast<uintptr_t>(init_code.AllocationBase);
        MEMORY_BASIC_INFORMATION entry_code = {};
        windows_decode = windows_decode && window_decodes(written)
                         && VirtualQuery(reinterpret_cast<const void*>(entries[window]), &entry_code, sizeof(entry_code)) != 0
                         && entry_code.AllocationBase == init_code.AllocationBase && entry_code.Protect == init_code.Protect
                         && std::ranges::none_of(list_sort::WINDOW_LABELS, [&](SiteLabel other_label) {
                              const auto other = static_cast<size_t>(
                                  std::ranges::find(list_sort::WINDOW_LABELS, other_label) - list_sort::WINDOW_LABELS.begin());
                              return other < window && entries[other] == entries[window]
                                     && pair_of[other] != pair_of[window];
                            });
      }
      Expect(windows_decode,
             "scenery sort (T-B1): a written window is call qword [rip + 2]; jmp short to its end; an address in the "
             "DLL's code, each pair's windows their own");

      // T-B2: the written bytes run in a bed, their last 8 bytes pointing at a fake of the entry (System V) that
      // records its three arguments and its rsp and then overwrites every register a callee may: rax, rcx, rdx, rsi,
      // rdi, r8-r11, xmm0-15. The second fake overwrites rbx too: the bed's own control.
      struct FakeRecord {
        uint64_t first = 0;
        uint64_t last = 0;
        uint64_t depth = 0;
        uint64_t stack = 0;
      };
      FakeRecord record;
      auto* const bed_code = static_cast<uint8_t*>(
          VirtualAlloc(nullptr, 3 * PAGE_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
      uint8_t* const fake = bed_code + PAGE_BYTES;
      uint8_t* const fake_writing_rbx = bed_code + (2 * PAGE_BYTES);
      const auto write_fake = [&record](uint8_t* code, bool writes_rbx) {
        const auto emit = [&code](std::initializer_list<uint8_t> bytes) {
          code = std::copy(bytes.begin(), bytes.end(), code);
        };
        const auto emit_value = [&code](uint64_t value) {
          std::memcpy(code, &value, sizeof(value));
          code += sizeof(value);
        };
        emit({0x48, 0xb8});  // mov rax, &record
        emit_value(reinterpret_cast<uint64_t>(&record));
        emit({0x48, 0x89, 0x38, 0x48, 0x89, 0x70, 0x08});        // mov [rax], rdi; mov [rax + 8], rsi
        emit({0x48, 0x89, 0x50, 0x10, 0x48, 0x89, 0x60, 0x18});  // mov [rax + 16], rdx; mov [rax + 24], rsp
        emit({0x48, 0xb9});                                      // mov rcx, a value no register held
        emit_value(0xc10bbe7ed0c10bbe);
        emit({0x48, 0x89, 0xc8, 0x48, 0x89, 0xca, 0x48, 0x89, 0xce, 0x48, 0x89, 0xcf});  // mov rax / rdx / rsi / rdi, rcx
        emit({0x49, 0x89, 0xc8, 0x49, 0x89, 0xc9, 0x49, 0x89, 0xca, 0x49, 0x89, 0xcb});  // mov r8 / r9 / r10 / r11, rcx
        emit({0x66, 0x48, 0x0f, 0x6e, 0xc1});                                            // movq xmm0, rcx
        for (uint8_t number = 1; number < 16; ++number) {                                // movaps xmm1-15, xmm0
          if (number >= 8) {
            emit({0x44});
          }
          emit({0x0f, 0x28, static_cast<uint8_t>(0xc0 | ((number & 7) << 3))});
        }
        if (writes_rbx) {
          emit({0x48, 0x89, 0xcb});  // mov rbx, rcx
        }
        emit({0xc3});
      };
      write_fake(fake, false);
      write_fake(fake_writing_rbx, true);
      // `written` run with the fake `entry` in its last 8 bytes. Alone: on a 16-byte stack line, as a window is in
      // its function; every register the game keeps across a call comes back and rsp is where it was. With
      // `stock_tail`: from where a function starts (8 bytes off a line), behind the pushes that the window's own
      // tail pops, with that tail from the table's margin up to its ret; then eax is the count the game's function
      // returns (r14d) too. Bytes that do not decode are not run. False: one of these did not hold.
      const auto window_runs = [&](const Site& site, const uint8_t* written, const uint8_t* entry, bool stock_tail) {
        if (!window_decodes(written)) return false;
        std::vector<uint8_t> code;
        uint32_t frame = 0;
        std::array<uint8_t, SITE_MARGIN + 4> tail = {};
        std::copy_n(site.window.data() + SITE_MARGIN + site.length, SITE_MARGIN, tail.begin());
        size_t tail_bytes = 0;
        if (stock_tail) {
          // The tail's instructions: pop r64, add rsp, imm8, mov eax / ebp, r14d, mov eax, ebp, up to ret. Each pop
          // gets its push at the bed's start, the add its sub behind them.
          while (tail_bytes < SITE_MARGIN && tail[tail_bytes] != 0xc3) {
            const uint8_t* next = tail.data() + tail_bytes;
            if ((next[0] & 0xf8) == 0x58) {
              code.insert(code.begin(), static_cast<uint8_t>(next[0] - 8));
              tail_bytes += 1;
              frame += 8;
            } else if (next[0] == 0x41 && (next[1] & 0xf8) == 0x58) {
              code.insert(code.begin(), {uint8_t{0x41}, static_cast<uint8_t>(next[1] - 8)});
              tail_bytes += 2;
              frame += 8;
            } else if (next[0] == 0x48 && next[1] == 0x83 && next[2] == 0xc4) {
              code.insert(code.end(), {uint8_t{0x48}, uint8_t{0x83}, uint8_t{0xec}, next[3]});
              tail_bytes += 4;
              frame += next[3];
            } else if (next[0] == 0x44 && next[1] == 0x89 && (next[2] == 0xf0 || next[2] == 0xf5)) {
              tail_bytes += 3;
            } else if (next[0] == 0x89 && next[1] == 0xe8) {
              tail_bytes += 2;
            } else {
              return false;
            }
          }
          if (tail_bytes >= SITE_MARGIN) return false;
        }
        code.insert(code.end(), written, written + 8);
        code.resize(code.size() + sizeof(entry));
        std::memcpy(code.data() + code.size() - sizeof(entry), &entry, sizeof(entry));
        code.insert(code.end(), tail.begin(), tail.begin() + tail_bytes);
        Registers in;
        for (size_t number = 0; number < in.gpr.size(); ++number) {
          in.gpr[number] = 0x5e0000 + number;
        }
        Registers out;
        record = {};
        uintptr_t capture = 0;
        WriteMidBed(bed_code, code, 0, (stock_tail ? 0x28 : 0x20), 0, {}, &capture);
        reinterpret_cast<MidBed>(bed_code)(&in, &out);
        constexpr std::array<size_t, 6> KEPT = {3, 5, 12, 13, 14, 15};  // rbx, rbp, r12-r15
        return record.first == in.gpr[7] && record.last == in.gpr[6] && record.depth == in.gpr[2]
               && (record.stack + 8) % 16 == 0 && out.gpr[4] == record.stack + 8 + frame
               && std::ranges::all_of(KEPT, [&](size_t number) { return out.gpr[number] == in.gpr[number]; })
               && (!stock_tail || static_cast<uint32_t>(out.gpr[0]) == static_cast<uint32_t>(in.gpr[14]));
      };
      bool windows_run = true;
      bool rbx_write_seen = true;
      bool wrong_bytes_seen = true;
      for (const SiteLabel label : list_sort::WINDOW_LABELS) {
        const Site& site = SITES[label];
        const uint8_t* written = at(site.address);
        if (!window_runs(site, written, fake, false) || !window_runs(site, written, fake, true)) {
          std::printf("  scenery sort: window %s did not run as written\n", LABEL_WORDS[label]);
          windows_run = false;
        }
        rbx_write_seen = rbx_write_seen && !window_runs(site, written, fake_writing_rbx, false);
        // M8 and M9: the jmp two bytes short, into the address; the call's displacement 0, which reads the jmp.
        std::array<uint8_t, list_sort::WINDOW_BYTES> short_jump = {};
        std::memcpy(short_jump.data(), written, short_jump.size());
        auto no_displacement = short_jump;
        short_jump[7] = 0x06;
        no_displacement[2] = 0x00;
        for (const auto& wrong : {short_jump, no_displacement}) {
          wrong_bytes_seen = wrong_bytes_seen && !window_decodes(wrong.data())
                             && !window_runs(site, wrong.data(), fake, false);
        }
      }
      Expect(windows_run,
             "scenery sort (T-B2): each written window calls its last 8 bytes' address with the game's three "
             "arguments on an aligned stack and goes on behind itself; with its own tail the function returns its "
             "count and its caller's registers");
      Expect(rbx_write_seen, "scenery sort control M13: a fake sort that writes rbx fails T-B2");
      Expect(wrong_bytes_seen,
             "scenery sort controls M8, M9: a jmp short of 6 and a call displacement of 0 fail T-B1, and T-B2 by its "
             "decode guard (neither is run)");

      if (plugin.game_started != nullptr) {
        plugin.game_started(&api);
        Expect(plugin.block->rows_changed.load() == 0 && logged_line(started_line(code_sites + WINDOWS))
                   && !Logged("changed after we patched it"),
               "game start: the written windows and their game functions are unchanged");
        Expect(changed_at_start(plugin, GAME_CODE, lone_site.address + 3) && logged_line(changed_line(lone_site))
                   && !logged_line(changed_line(shared_site)),
               "scenery sort (T-G7): a changed byte of a written window's call is seen at game start");
        Expect(changed_at_start(plugin, GAME_CODE, lone_site.address + 9) && logged_line(changed_line(lone_site)),
               "scenery sort (T-G7): a changed byte of a written window's address is seen at game start");
        Expect(changed_at_start(plugin, GAME_CODE, targets[lone_window].final_pass + 0x40) && logged_line(changed_line(lone_site))
                   && !logged_line(changed_line(shared_site)),
               "scenery sort (T-G7): a changed byte of a window's game function is seen at game start, in that "
               "window's words alone");
      }

      // T-F1: recording fakes at the four pairs' own addresses, written after the init and the game start read
      // those bytes. A list over the limit, through each written window's own address as the game's call goes,
      // reaches that window's own two fakes, the loop's first, with the list as it came.
      for (size_t window = 0; window < WINDOWS; ++window) {
        WriteJump(targets[window].loop, reinterpret_cast<void*>(LIST_LOOP_FAKES[pair_of[window]]));
        WriteJump(targets[window].final_pass, reinterpret_cast<void*>(LIST_FINAL_FAKES[pair_of[window]]));
      }
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      constexpr uint64_t DEPTH = 0x5a17;
      std::vector<SceneryInstance> items(1000);
      std::mt19937_64 key_random(0x1601);
      for (SceneryInstance& item : items) {
        item.key = key_random();
      }
      std::vector<void*> short_list(items.size());
      std::vector<void*> long_list(list_sort::CAP + 1);
      for (size_t index = 0; index < long_list.size(); ++index) {
        long_list[index] = &items[index % items.size()];
      }
      std::copy_n(long_list.begin(), short_list.size(), short_list.begin());
      std::vector<void*> short_sorted = short_list;
      std::stable_sort(short_sorted.begin(), short_sorted.end(), [](const void* left, const void* right) {
        return static_cast<const SceneryInstance*>(left)->key < static_cast<const SceneryInstance*>(right)->key;
      });
      // This thread's record holds `window`'s own loop fake and then its final fake, each called with `list`'s
      // range, and `list` is still `before`.
      const auto went_to_own_pair = [&](size_t window, const std::vector<void*>& list, const std::vector<void*>& before) {
        auto** const first = const_cast<void**>(list.data());
        const int loop_number = static_cast<int>(2 * pair_of[window]) + 1;
        return list == before
               && list_sort_calls
                      == std::vector<ListSortCall>{
                          {.target = loop_number, .first = first, .last = first + list.size(), .depth = DEPTH},
                          {.target = loop_number + 1, .first = first, .last = first + list.size()}};
      };
      const auto product_allocate = list_sort::allocate;
      list_sort::allocate = &CountedListAllocate;
      bool over_limit_to_own_pair = true;
      bool sorted_by_entry = true;
      bool no_memory_to_own_pair = true;
      for (size_t window = 0; window < WINDOWS; ++window) {
        const auto entry = reinterpret_cast<list_sort::ListSortFn>(entries[window]);
        const std::vector<void*> long_before = long_list;
        list_sort_calls.clear();
        entry(long_list.data(), long_list.data() + long_list.size(), DEPTH);
        over_limit_to_own_pair = over_limit_to_own_pair && went_to_own_pair(window, long_list, long_before);
        std::vector<void*> list = short_list;
        list_sort_calls.clear();
        entry(list.data(), list.data() + list.size(), DEPTH);
        sorted_by_entry = sorted_by_entry && list == short_sorted && list_sort_calls.empty();
        // The same entry as this test's own code, whose memory comes through the seam: none for the first buffer of
        // a thread.
        list_sort_failing_allocation = 1;
        list_sort_allocations = 0;
        std::thread([&] {
          std::vector<void*> unsorted = short_list;
          list_sort::ENTRIES[window].function(unsorted.data(), unsorted.data() + unsorted.size(), DEPTH);
          no_memory_to_own_pair = no_memory_to_own_pair && went_to_own_pair(window, unsorted, short_list);
        }).join();
      }
      list_sort_failing_allocation = 0;
      list_sort::allocate = product_allocate;
      Expect(over_limit_to_own_pair,
             "scenery sort (T-F1): through each written window a list over the limit goes to that window's own two "
             "game functions, the loop first, with the game's three arguments");
      Expect(sorted_by_entry && no_memory_to_own_pair,
             "scenery sort (T-F1): a list that fits is sorted by the window's entry and calls nothing of the game; "
             "without memory it goes to that window's own two game functions");
      Expect(lines_with("went to the game's sort") == 1,
             "scenery sort: one line for the first list that went to the game's sort, none for the later ones");
    }
    {
      // T-C1: the census. With the sort on (no key, its default) and the test arm's key, each window is written with
      // its census entry: an address of the DLL of its own, not its sort entry's.
      wchar_t exe_path[MAX_PATH] = {};
      GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
      std::wstring frame_path = exe_path;
      frame_path.resize(frame_path.rfind(L'\\') + 1);
      frame_path += SORT_CENSUS_FILE;
      DeleteFileW(frame_path.c_str());
      sort_ini(true, nullptr);
      WritePrivateProfileStringW(INI_SECTION, INI_SORT_CENSUS, L"1", ini_path.c_str());
      const auto [plugin, result] = init_case(L"sort_census", 0);
      MEMORY_BASIC_INFORMATION init_code = {};
      VirtualQuery(reinterpret_cast<const void*>(plugin.init), &init_code, sizeof(init_code));
      std::array<list_sort::ListSortFn, WINDOWS> census_entries = {};
      bool census_entries_written = true;
      for (size_t window = 0; window < WINDOWS; ++window) {
        const uint8_t* written = at(SITES[list_sort::WINDOW_LABELS[window]].address);
        uintptr_t entry = 0;
        std::memcpy(&entry, written + 8, sizeof(entry));
        census_entries[window] = reinterpret_cast<list_sort::ListSortFn>(entry);
        census_entries_written = census_entries_written && window_decodes(written)
                                 && entry - reinterpret_cast<uintptr_t>(init_code.AllocationBase) != sort_entry_offsets[window]
                                 && std::ranges::count(census_entries, census_entries[window]) == 1;
      }
      char on_line[1400];
      std::snprintf(on_line, sizeof(on_line),
                    "renodx_attila64: scenery sort census: on (each list by its window's own sort, a copy by ours; one "
                    "frame to %ls)",
                    frame_path.c_str());
      Expect(result == 0 && windows_say([](const Site&) { return "applied"; }) && logged_count(sort_line(WINDOWS)) == 1
                 && logged_count(on_line) == 1 && lines_with("scenery sort census") == 1 && census_entries_written,
             "scenery sort census (T-C1): with both keys and the test arm's every window is written with a census "
             "entry of its own, one line");

      // The windows' own functions for this case, by pair: sorts that keep equal keys in order at the shared pair
      // and the third, one that reverses them at the second, none at all at the fourth.
      const std::array<list_sort::ListSortFn, 4> pair_loops = {&SortingListLoop<0>, &SortingListLoop<1>,
                                                               &SortingListLoop<0>, &SortingListLoop<2>};
      for (size_t window = 0; window < WINDOWS; ++window) {
        WriteJump(targets[window].loop, reinterpret_cast<void*>(pair_loops[pair_of[window]]));
        WriteJump(targets[window].final_pass, reinterpret_cast<void*>(&IdleListFinal));
      }
      // Four kinds of list in turn: 40 keys that all differ, across all 64 bits, out of order (the radix passes
      // over pairs); 20 items of three keys out of order (insertion); 10 in order; 50 items of three keys a few
      // bits apart, out of order (the radix passes over packed words).
      constexpr std::array<size_t, 4> KIND_ITEMS = {40, 20, 10, 50};
      constexpr std::array<uint64_t, 3> TIE_KEYS = {7, 3, 5};
      std::vector<SceneryInstance> items(*std::ranges::max_element(KIND_ITEMS));
      std::vector<void*> list;
      const auto list_of_kind = [&](size_t kind) {
        list.resize(KIND_ITEMS[kind]);
        for (size_t index = 0; index < list.size(); ++index) {
          switch (kind) {
            case 0:  items[index].key = (index + 1) * 0x9e3779b97f4a7c15; break;
            case 1:  items[index].key = TIE_KEYS[index % TIE_KEYS.size()]; break;
            case 2:  items[index].key = index; break;
            default: items[index].key = 0x100 * TIE_KEYS[index % TIE_KEYS.size()]; break;
          }
          list[index] = &items[index];
        }
      };
      constexpr uint64_t DEPTH = 0x5a17;
      // Through each window's written address, as the game's call goes: 10,000 lists in all, each window a count
      // of its own, the last list the 5,000th the radix passes sort.
      constexpr std::array<size_t, WINDOWS> WINDOW_LISTS = {1000, 1100, 1200, 1300, 1400, 1500, 2500};
      bool lists_by_original = true;
      for (size_t window = 0; window < WINDOWS; ++window) {
        for (size_t number = 0; number < WINDOW_LISTS[window]; ++number) {
          list_of_kind(number % KIND_ITEMS.size());
          std::vector<void*> by_original = list;
          pair_loops[pair_of[window]](by_original.data(), by_original.data() + by_original.size(), DEPTH);
          census_entries[window](list.data(), list.data() + list.size(), DEPTH);
          lists_by_original = lists_by_original && list == by_original;
        }
      }
      Expect(lists_by_original,
             "scenery sort census (T-C1): each list comes back as its window's own two functions order it");
      std::string census_line = "renodx_attila64: scenery sort census at 10000 lists: ";
      for (size_t window = 0; window < WINDOWS; ++window) {
        const size_t lists = WINDOW_LISTS[window];
        // The census's own list at the window's first call counts too: equal keys reversed there, or no order.
        const size_t key_differences = ((pair_of[window] == 3) ? (1 + ((lists * 3) / 4)) : 0);
        const size_t tie_differences = ((pair_of[window] == 1) ? (1 + (lists / 2)) : 0);
        char words[160];
        std::snprintf(words, sizeof(words), "%#x %zu lists, %zu with ties, %zu D_key, %zu D_tie, orig stable %s%s",
                      SITES[list_sort::WINDOW_LABELS[window]].address, lists, lists / 2, key_differences,
                      tie_differences, ((pair_of[window] == 0 || pair_of[window] == 2) ? "yes" : "no"),
                      ((window + 1 < WINDOWS) ? "; " : ""));
        census_line += words;
      }
      census_line += " | n<=32 2500, in-order 2500, radix 5000, packed 2500, pair 2500, largest n 50";
      Expect(logged_count(census_line) == 1 && lines_with("scenery sort census at ") == 1,
             "scenery sort census (T-C1): the line at the 10,000th list: each window's lists, ties and differences "
             "in its own place, whether its own sort keeps equal keys in order, and the ways the lists went");

      // The one-frame file: every list that starts within the span after the 5,000th radix list (the last list
      // above) is recorded while it fits, and the first list after the span writes the file. The same list again
      // and again until the file's line is there: the last call wrote it, the calls before it are the frame. A
      // census that never starts its span ends the wait after five seconds.
      list_of_kind(0);
      const std::vector<void*> frame_list = list;
      size_t frame_calls = 0;
      const auto frame_wait_end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
      while (lines_with("scenery sort census: one frame of ") == 0
             && std::chrono::steady_clock::now() < frame_wait_end) {
        list = frame_list;
        census_entries[0](list.data(), list.data() + list.size(), DEPTH);
        ++frame_calls;
      }
      const size_t list_bytes = (2 * sizeof(uint32_t)) + (frame_list.size() * 2 * sizeof(uint64_t));
      const size_t frame_lists = std::min(frame_calls - 1, (list_sort::TRACE_FILE_LIMIT - list_sort::TRACE_MAGIC.size()) / list_bytes);
      const size_t frame_bytes = list_sort::TRACE_MAGIC.size() + (frame_lists * list_bytes);
      char frame_line[1400];
      std::snprintf(frame_line, sizeof(frame_line),
                    "renodx_attila64: scenery sort census: one frame of %zu lists (%zu items, %zu bytes, %zu lists "
                    "left out) to %ls",
                    frame_lists, frame_lists * frame_list.size(), frame_bytes, frame_calls - 1 - frame_lists,
                    frame_path.c_str());
      std::vector<char> frame;
      {
        std::ifstream frame_file(frame_path, std::ios::binary);
        frame.assign(std::istreambuf_iterator<char>(frame_file), std::istreambuf_iterator<char>());
      }
      // The file's first and last list: the window's address, the count, then each item's key and its pointer less
      // the list's lowest.
      const auto lowest = reinterpret_cast<uintptr_t>(*std::ranges::min_element(frame_list));
      const auto holds_list = [&](size_t at_byte) {
        std::array<uint32_t, 2> head = {};
        std::memcpy(head.data(), frame.data() + at_byte, sizeof(head));
        bool held = head[0] == SITES[list_sort::WINDOW_LABELS[0]].address && head[1] == frame_list.size();
        for (size_t index = 0; held && index < frame_list.size(); ++index) {
          std::array<uint64_t, 2> item = {};
          std::memcpy(item.data(), frame.data() + at_byte + sizeof(head) + (index * sizeof(item)), sizeof(item));
          held = item[0] == static_cast<const SceneryInstance*>(frame_list[index])->key
                 && item[1] == reinterpret_cast<uintptr_t>(frame_list[index]) - lowest;
        }
        return held;
      };
      Expect(frame_calls > 1 && logged_count(frame_line) == 1 && frame.size() == frame_bytes && frame_lists != 0
                 && std::equal(list_sort::TRACE_MAGIC.begin(), list_sort::TRACE_MAGIC.end(), frame.begin())
                 && holds_list(list_sort::TRACE_MAGIC.size()) && holds_list(frame_bytes - list_bytes),
             "scenery sort census: the one-frame file holds the lists that started in the span, as they came, up to "
             "its size limit, and its line says how many");
      DeleteFileW(frame_path.c_str());

      // L-R0d's reader: that file's lists stay in order through the sort; a file of its own with ties out of order
      // (20 items for the insertion, 5,000 for the radix passes) shows M1 and M11 on one list each; a cut file is
      // not whole.
      const SortFrameCounts frame_counts = sort_frame_through_controls(frame, FRAME_SORTS);
      std::vector<char> tie_frame(list_sort::TRACE_MAGIC.begin(), list_sort::TRACE_MAGIC.end());
      for (const uint32_t count : {uint32_t{20}, uint32_t{5000}}) {
        const std::array<uint32_t, 2> head = {SITES[list_sort::WINDOW_LABELS[0]].address, count};
        tie_frame.insert(tie_frame.end(), reinterpret_cast<const char*>(head.data()),
                         reinterpret_cast<const char*>(head.data() + head.size()));
        for (uint32_t index = 0; index < count; ++index) {
          const std::array<uint64_t, 2> item = {(count - index) % 4, uint64_t{index} * sizeof(SceneryInstance)};
          tie_frame.insert(tie_frame.end(), reinterpret_cast<const char*>(item.data()),
                           reinterpret_cast<const char*>(item.data() + item.size()));
        }
      }
      const SortFrameCounts tie_counts = sort_frame_through_controls(tie_frame, FRAME_SORTS);
      Expect(frame_counts.whole && frame_counts.lists == frame_lists && frame_counts.differ[0] == 0
                 && tie_counts.whole && tie_counts.lists == 2 && tie_counts.tie_lists == 2
                 && tie_counts.differ == std::array<size_t, 3>{0, 1, 1}
                 && !sort_frame_through_controls(std::span(tie_frame).first(tie_frame.size() - 1), FRAME_SORTS).whole,
             "scenery sort census (L-R0d): the one-frame file's lists stay in std::stable_sort's order through the "
             "sort, and a file with ties shows M1 on its short list and M11 on its long one");
      // The reader's verdicts: the two files above pass; a cut file, an empty one and one without the mark are
      // invalid; the tie file fails with a wrong sort in the sort's place, and with the sort in both controls' place.
      const auto verdict_with = [&](int sort, int first_control, int second_control) {
        return sort_frame_verdict(sort_frame_through_controls(
            tie_frame, {FRAME_SORTS[sort], FRAME_SORTS[first_control], FRAME_SORTS[second_control]}));
      };
      std::vector<char> other_mark = tie_frame;
      other_mark[0] ^= 1;
      const auto verdict_of = [&](std::span<const char> file) {
        return sort_frame_verdict(sort_frame_through_controls(file, FRAME_SORTS));
      };
      Expect(sort_frame_verdict(frame_counts) == SORT_FILE_PASS && sort_frame_verdict(tie_counts) == SORT_FILE_PASS
                 && verdict_of(std::span(tie_frame).first(tie_frame.size() - 1)) == SORT_FILE_INVALID
                 && verdict_of({}) == SORT_FILE_INVALID
                 && verdict_of(std::span(tie_frame).first(list_sort::TRACE_MAGIC.size())) == SORT_FILE_INVALID
                 && verdict_of(other_mark) == SORT_FILE_INVALID,
             "scenery sort census (L-R0d): the reader passes whole files and calls a cut one, an empty one, one "
             "without lists and one without the mark invalid");
      Expect(verdict_with(1, 1, 2) == SORT_FILE_FAIL && verdict_with(2, 1, 2) == SORT_FILE_FAIL
                 && verdict_with(0, 0, 0) == SORT_FILE_FAIL && verdict_with(0, 1, 0) == SORT_FILE_PASS
                 && verdict_with(0, 0, 2) == SORT_FILE_PASS,
             "scenery sort census (L-R0d): the reader fails a sort that leaves ties out of order (M1's, M11's) and a "
             "frame with ties on which neither control differs; one control that differs is enough");

      // T-C1's other half, on this test's own copy of the census (its state is each binary's own): through the
      // census entries a window's lists land in that window's counts; control M20, entries that count every window
      // as the first, puts them all into the first window's.
      const auto own_lists = [] {
        std::array<uint64_t, WINDOWS> lists = {};
        for (size_t window = 0; window < WINDOWS; ++window) {
          lists[window] = list_sort::census.windows[window].lists.load();
        }
        return lists;
      };
      std::array<uint64_t, WINDOWS> expected_lists = own_lists();
      for (size_t window = 0; window < WINDOWS; ++window) {
        for (size_t number = 0; number <= window; ++number) {
          list = frame_list;
          list_sort::ENTRIES[window].census_function(list.data(), list.data() + list.size(), DEPTH);
          ++expected_lists[window];
        }
      }
      Expect(own_lists() == expected_lists,
             "scenery sort census (T-C1): each census entry counts into its own window's place");
      for (size_t window = 0; window < WINDOWS; ++window) {
        list = frame_list;
        M20_CENSUS_ENTRIES[window](list.data(), list.data() + list.size(), DEPTH);
        ++expected_lists[window];
      }
      auto all_in_first = expected_lists;
      for (size_t window = 1; window < WINDOWS; ++window) {
        --all_in_first[window];
        ++all_in_first[0];
      }
      Expect(own_lists() != expected_lists && own_lists() == all_in_first,
             "scenery sort census control M20: entries that pass window 0 for every window fail T-C1");
    }
    {
      // T-G3: one changed byte of one window: that window keeps the game's calls, the others are written.
      sort_ini(true, L"1");
      const auto [plugin, result] = init_case(L"sort_window_changed", lone_site.address + 6);
      *at(lone_site.address + 6) ^= 1;
      Expect(groups_in(plugin, result, 1, lone_site, REFUSAL_DIFFERS) && windows_say([&](const Site& site) {
               return (&site == &lone_site) ? "skipped (DIFFERS)" : "applied";
             }) && logged_count(sort_line(WINDOWS - 1)) == 1,
             "scenery sort (T-G3): a changed byte of one window takes that window's group out; the others are "
             "written");
    }
    // T-G4, T-G4b: a changed byte of the shared pair's final pass (behind the loader's own check there), or of its
    // loop's compare: every window of that pair is out, each of the others is written.
    for (const auto& [folder, changed] : {std::pair<const wchar_t*, uintptr_t>{L"sort_final_changed", targets[0].final_pass + 0x3c},
                                          {L"sort_compare_changed", targets[0].loop + 0x5c}}) {
      sort_ini(true, L"1");
      const auto [plugin, result] = init_case(folder, changed);
      Expect(groups_in(plugin, result, shared_pair_windows, shared_site, REFUSAL_HELD)
                 && windows_say([&](const Site& site) {
                      return (list_sort::TargetsOf(site).loop == targets[0].loop) ? "skipped (HELD)" : "applied";
                    })
                 && logged_count(sort_line(WINDOWS - shared_pair_windows)) == 1,
             "scenery sort (T-G4, T-G4b): a changed byte of the shared pair's game code takes its four windows out; "
             "the other three are written");
    }
  }

  // The maths kernels (game_code.hpp MATHS_KERNELS) as the DLL's init placed them, entered through their written call
  // sites, against the game's own x87 windows: the same thunk, the same state and memory going in.
  std::printf("  the maths kernels\n");
  // The x87 state, which the thunk does not carry: the control word, the stack's top and the tag word. fnstenv masks
  // every x87 exception as a side effect, so the control word it stored is loaded again at once: the next run, and the
  // FP gate's cases with an exception unmasked, are in the state they set.
  struct X87Environment {
    uint16_t control = 0;
    uint16_t reserved_0 = 0;
    uint16_t status = 0;
    uint16_t reserved_1 = 0;
    uint16_t tags = 0;
    uint16_t reserved_2 = 0;
    std::array<uint32_t, 4> pointers = {};
  };
  const auto x87_state = [] {
    X87Environment environment;
    __asm__ volatile("fnstenv %0\n\tfldcw %0" : "+m"(environment));
    return std::array<uint16_t, 3>{environment.control, static_cast<uint16_t>((environment.status >> 11) & 7),
                                   environment.tags};
  };
  // An empty x87 stack with this control word: what a run starts from (a window whose fsincos refuses its input pops
  // one register more than it pushed, in the game as here).
  const auto x87_start = [](uint16_t control_word) { __asm__ volatile("fninit\n\tfldcw %0" : : "m"(control_word)); };
  constexpr uint16_t CONTROL_WORD_DEFAULT = 0x027f;
  // jmp rel32 to the thunk's pad for code that ends in the image.
  const auto jump_to_exit = [&](uint8_t* jump) {
    const auto displacement = static_cast<int32_t>(static_cast<intptr_t>(exit_pad) - reinterpret_cast<intptr_t>(jump + 5));
    jump[0] = 0xe9;
    std::memcpy(jump + 1, &displacement, sizeof(displacement));
  };
  // The references: each window's bytes from the game (the held ranges' copies taken above), the jump behind them.
  // A jump entry form's site has none: its window is its whole function, which its own cases run in the image.
  constexpr size_t MATHS_REFERENCE_BYTES = 0x48;
  static_assert(std::ranges::all_of(CALL_SITES, [](const CallSite& call) {
    return FORM_JUMP_ENTRY[call.form] || call.window_end - SITES[call.label].address + 5 <= MATHS_REFERENCE_BYTES;
  }));
  auto* maths_references = static_cast<uint8_t*>(api.code_near_game(CALL_SITES.size() * MATHS_REFERENCE_BYTES));
  for (size_t index = 0; index < CALL_SITES.size(); ++index) {
    if (FORM_JUMP_ENTRY[CALL_SITES[index].form]) continue;
    const uint32_t address = SITES[CALL_SITES[index].label].address;
    const auto range = std::ranges::find_if(
        HELD_RANGES, [address](const HeldRange& held) { return held.lo <= address && address < held.hi; });
    const uint8_t* game = game_bytes[static_cast<size_t>(range - HELD_RANGES.begin())].data() + SITE_MARGIN
                          + (address - range->lo);
    uint8_t* reference = maths_references + (index * MATHS_REFERENCE_BYTES);
    jump_to_exit(std::copy(game, game + (CALL_SITES[index].window_end - address), reference));
    if (CALL_SITES[index].form != FORM_ATAN2_LRINT) continue;
    // An atan2_lrint window's tail multiplies by the float at rip + displacement: mulss xmm0, [rip + d], behind the
    // atan2 window and the load of [y]. The copy reads the same float: its displacement counts from the copy.
    constexpr std::array<uint8_t, 4> SCALE_MULTIPLY = {0xf3, 0x0f, 0x59, 0x05};
    uint8_t* const tail = reference + (CALL_SITES[index].plain_end - address);
    uint8_t* const field =
        std::search(tail, tail + 13, SCALE_MULTIPLY.begin(), SCALE_MULTIPLY.end()) + SCALE_MULTIPLY.size();
    int32_t displacement = 0;
    std::memcpy(&displacement, field, sizeof(displacement));
    Expect(field - reference <= 23 + 9 + 4
               && address + (field - reference) + sizeof(displacement) + displacement == LRINT_SCALE_ADDRESS,
           "maths: an atan2_lrint window's tail multiplies by the float at LRINT_SCALE_ADDRESS");
    displacement = static_cast<int32_t>(static_cast<intptr_t>(LRINT_SCALE_ADDRESS)
                                        - reinterpret_cast<intptr_t>(field + sizeof(displacement)));
    std::memcpy(field, &displacement, sizeof(displacement));
  }
  FlushInstructionCache(GetCurrentProcess(), maths_references, CALL_SITES.size() * MATHS_REFERENCE_BYTES);
  // The slots and the block of the copy just loaded, from its init's line (zeros: no such line).
  const auto maths_placed = []() -> std::pair<uintptr_t, uintptr_t> {
    constexpr std::string_view SLOTS = "renodx_attila64: game code: x87 maths slots ";
    constexpr std::string_view KERNELS = ", kernels ";
    const std::shared_lock lock(log_mutex);
    for (const std::string& line : log_lines) {
      const size_t kernels = line.find(KERNELS);
      if (!line.starts_with(SLOTS) || kernels == std::string::npos) continue;
      return {std::strtoull(line.c_str() + SLOTS.size(), nullptr, 16),
              std::strtoull(line.c_str() + kernels + KERNELS.size(), nullptr, 16)};
    }
    return {};
  };
  // The lrint kernel and atan2_lrint's slot of the copy just loaded, from its init's line (zeros: no such line).
  const auto lrint_placed = []() -> std::pair<uintptr_t, uintptr_t> {
    constexpr std::string_view KERNEL = "renodx_attila64: game code: lrint kernel ";
    constexpr std::string_view SLOT = ", slot ";
    const std::shared_lock lock(log_mutex);
    for (const std::string& line : log_lines) {
      const size_t slot = line.find(SLOT);
      if (!line.starts_with(KERNEL) || slot == std::string::npos) continue;
      return {std::strtoull(line.c_str() + KERNEL.size(), nullptr, 16),
              std::strtoull(line.c_str() + slot + SLOT.size(), nullptr, 16)};
    }
    return {};
  };
  // Whether the block at `kernels` is `expected` (KERNEL_BLOCK_LRINT or KERNEL_BLOCK_PLAIN) with one address in both
  // of its latch fields.
  const auto block_is = [&](uintptr_t kernels, std::array<uint8_t, game_code::KERNEL_BLOCK_BYTES> expected) {
    for (const uint16_t offset : game_code::MATHS_LATCH_ADDRESSES) {
      std::memcpy(expected.data() + offset, at(kernels + game_code::MATHS_LATCH_ADDRESSES[0]), sizeof(uintptr_t));
    }
    return std::memcmp(at(kernels), expected.data(), expected.size()) == 0;
  };
  // The written bytes of the atan2_lrint sites 0x846f6f (8-bit slot words) and 0x848eb6 (32-bit ones) as literals:
  // the call through `slot_of(site)`, then the jmp short over the int tail (lrint: eb 22 / eb 37) or to the atan2
  // window's end (plain: eb 06 / eb 0f), then the words y, x.
  const auto lrint_sites_hold = [&](bool lrint, const auto& slot_of) {
    struct LrintSite {
      SiteLabel label = LABEL_COUNT;
      std::array<uint8_t, 6> lrint_tail = {};
      std::array<uint8_t, 6> plain_tail = {};
    };
    bool held = true;
    for (const LrintSite& row : {LrintSite{.label = LABEL_X87_ATAN2_846F6F,
                                           .lrint_tail = {0xeb, 0x22, 0x0c, 0x00, 0x08, 0x00},
                                           .plain_tail = {0xeb, 0x06, 0x0c, 0x00, 0x08, 0x00}},
                                 LrintSite{.label = LABEL_X87_ATAN2_848EB6,
                                           .lrint_tail = {0xeb, 0x37, 0x9c, 0x00, 0x98, 0x00},
                                           .plain_tail = {0xeb, 0x0f, 0x9c, 0x00, 0x98, 0x00}}}) {
      const Site& site = SITES[row.label];
      std::array<uint8_t, 12> written = {0xff, 0x15};
      const auto displacement =
          static_cast<int32_t>(slot_of(site) - (uintptr_t{site.address} + game_code::CALL_SITE_SLOT_END));
      std::memcpy(written.data() + 2, &displacement, sizeof(displacement));
      std::ranges::copy((lrint ? row.lrint_tail : row.plain_tail), written.begin() + game_code::CALL_SITE_SLOT_END);
      held = held && site.length == written.size() && std::memcmp(at(site.address), written.data(), written.size()) == 0;
    }
    return held;
  };
  // The loaded copy's latches (the block's movabs holds their address), and the same jump where each written site's
  // window ends in the image; after an init, which checks those bytes as the game's first. Not behind a jump entry
  // form's window: it ends with its function, whose ret ends the run, and the next function's bytes stay the game's.
  game_code::MathsLatches* maths_latches = nullptr;
  const auto maths_ready = [&](uintptr_t kernels) {
    std::memcpy(&maths_latches, at(kernels + game_code::MATHS_LATCH_ADDRESSES[0]), sizeof(maths_latches));
    for (const CallSite& call : CALL_SITES) {
      if (FORM_JUMP_ENTRY[call.form]) continue;
      jump_to_exit(at(call.window_end));
      FlushInstructionCache(GetCurrentProcess(), at(call.window_end), 5);
    }
  };
  // One window twice from the same state, memory and x87 control word: the game's bytes, then the written site. What
  // the site left other than the game's bytes did (nullptr: nothing; the result slots are part of the memory), and the
  // kernel's way by its latches, cleared first: 'f' the fast path stored, 'g' the FP gate missed, 'c' neither (an
  // input class, or the rounding test). Below rsp only the return address and the kernel's frame (with its own call's
  // return address, the Ziv leaf's) may differ; MXCSR's precision flag may be set where the window sets the x87 status
  // word's.
  struct WindowRun {
    const char* differs = nullptr;
    char path = 0;
  };
  constexpr size_t MATHS_BELOW_RSP = 8 + 0xc8 + 8;
  const auto window_run = [&](size_t index, std::array<uint32_t, 2> inputs, CpuState in, uint16_t control_word) {
    const CallSite& call = CALL_SITES[index];
    in.gpr[RSP] = arena_at(ARENA_RSP);
    for (size_t input = 0; input < ((call.form == FORM_SINCOS || call.form == FORM_SIN) ? 1U : 2U); ++input) {
      std::memcpy(arena.bytes.data() + ARENA_RSP + call.words[input], &inputs[input], sizeof(uint32_t));
    }
    const Arena before = arena;
    x87_start(control_word);
    CpuState game_out;
    run(reinterpret_cast<uintptr_t>(maths_references + (index * MATHS_REFERENCE_BYTES)), in, &game_out);
    const std::array<uint16_t, 3> game_x87 = x87_state();
    const Arena game_arena = arena;
    arena = before;
    maths_latches->fp_state_seen = 0;
    for (std::atomic<uint8_t>& used : maths_latches->used) {
      used = 0;
    }
    x87_start(control_word);
    CpuState out;
    run(SITES[call.label].address, in, &out);
    const std::array<uint16_t, 3> x87 = x87_state();
    WindowRun result = {.path = 'c'};
    if (maths_latches->fp_state_seen != 0) {
      result.path = 'g';
    } else if (maths_latches->used[call.form] != 0
               || (call.form == FORM_ATAN2_LRINT && maths_latches->used[FORM_ATAN2] != 0)) {
      // An atan2_lrint site written as plain atan2 stores through atan2's path.
      result.path = 'f';
    }
    game_out.mxcsr |= MXCSR_PRECISION;
    out.mxcsr |= MXCSR_PRECISION;
    result.differs = difference(game_out, out, ~uint64_t{0});
    if (result.differs == nullptr && (x87 != game_x87 || x87[0] != control_word || x87[2] != 0xffff)) {
      result.differs = "the x87 control word, top or tags";
    }
    if (result.differs == nullptr
        && (!std::equal(arena.bytes.begin(), arena.bytes.begin() + (ARENA_RSP - MATHS_BELOW_RSP),
                        game_arena.bytes.begin())
            || !std::equal(arena.bytes.begin() + ARENA_RSP, arena.bytes.end(), game_arena.bytes.begin() + ARENA_RSP))) {
      result.differs = "the memory";
    }
    return result;
  };
  // The floats' classes: zeros, the denormals' ends, the smallest normal, 1, the largest, infinity, quiet and
  // signalling NaNs.
  constexpr std::array<uint32_t, 20> FLOAT_EDGES = {
      0x00000000, 0x80000000, 0x00000001, 0x80000001, 0x007fffff, 0x807fffff, 0x00800000,
      0x80800000, 0x3f800000, 0xbf800000, 0x7f7fffff, 0xff7fffff, 0x7f800000, 0xff800000,
      0x7fc00001, 0x7fffffff, 0xffc00000, 0x7f800001, 0x7fbfffff, 0xff800001};
  // Rounding x flush-to-zero x denormals-are-zero with every exception masked, and no exception masked.
  std::array<uint32_t, 17> mxcsr_states = {};
  for (uint32_t state = 0; state < 16; ++state) {
    mxcsr_states[state] = MXCSR_DEFAULT | ((state & 3) << 13) | (((state & 4) != 0) ? 0x8000U : 0U)
                          | (((state & 8) != 0) ? 0x40U : 0U);
  }
  // A pointer's own alignment: 8, 4 and none.
  constexpr std::array<size_t, 3> ALIGNMENTS = {0, 4, 1};
  // The store-forward rewrites in place (STLF_ROWS): the generated rows hold the bytes as they were designed, and each
  // site, run in the mapped image on the game's bytes and on ours from the same state and memory, leaves the same
  // registers, flags, MXCSR and memory in 17 MXCSR states. Apart, and exactly: a pair row leaves unpcklps's lanes 1..3
  // in its first register, which the game's stores keep; a thunk row leaves the block's address in rax, which the
  // game's pop puts back, and does not write the push slot below the caller's rsp. The game's bytes twice differ in
  // nothing.
  std::printf("  the store-forward rewrites\n");
  const StlfMutant* stlf_mutant = nullptr;
  if (argc > 4 && std::wcscmp(argv[3], L"-mutant") == 0) {
    const std::wstring_view name = argv[4];
    const auto known = std::ranges::find_if(STLF_MUTANTS, [name](const StlfMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    if (known != STLF_MUTANTS.end()) {
      stlf_mutant = &*known;
      std::printf("  mutant %s is in\n", stlf_mutant->name);
    }
  }
  {
    // The init before this one may have left its writes.
    restore_rewrites();
    Expect(std::ranges::all_of(STLF_ROWS,
                               [](const StlfRow& row) {
                                 const Site& site = SITES[row.label];
                                 const Site& closer = SITES[row.closer];
                                 const auto patch = std::ranges::find(CODE_PATCHES, row.label, &CodePatch::label);
                                 return site.address == row.address && site.length == row.length
                                        && site.kind == SITE_PATCH && site.row == ROW_GAME_CODE
                                        && std::equal(row.game.begin(), row.game.begin() + row.length,
                                                      site.window.data() + SITE_MARGIN)
                                        && patch != CODE_PATCHES.end()
                                        && std::equal(row.ours.begin(), row.ours.begin() + row.length,
                                                      patch->bytes.begin())
                                        && closer.address == row.address + row.length
                                        && closer.length == row.closer_length && closer.kind == SITE_CHECK
                                        && closer.row == ROW_GAME_CODE && row.closer == row.label + 1
                                        && std::equal(row.closer_game.begin(),
                                                      row.closer_game.begin() + row.closer_length,
                                                      closer.window.data() + SITE_MARGIN);
                               }),
           "store-forward: the five rows, the bytes written and the check site behind each are the design's");
    std::mt19937_64 stlf_random(0x5eed1547);
    // The site in the image as the game has it, or with `bytes` over it.
    const auto write_site = [&](const Site& site, const uint8_t* bytes) {
      std::memcpy(at(site.address), bytes, site.length);
      FlushInstructionCache(GetCurrentProcess(), at(site.address), site.length);
    };
    // What the second copy of a row's cases runs: the plugin's bytes, or the mutant's over them.
    const auto ours_of = [&](const StlfRow& row) {
      return ((stlf_mutant != nullptr && stlf_mutant->label == row.label) ? stlf_mutant->bytes.data()
                                                                          : row.ours.data());
    };
    const auto stlf_expect = [](const StlfRow& row, const char* differs, const char* what) {
      if (differs != nullptr) {
        std::printf("    %s differs: %s\n", LABEL_WORDS[row.label], differs);
      }
      Expect(differs == nullptr, what);
    };

    // A pair row, from its site to its function's ret: rdi = where the pair goes (in a memory of random bytes), the
    // two floats in the row's registers, the return address the thunk's pad. `second` is the other copy's bytes; with
    // `apart` it is ours and must leave exactly unpcklps's lanes in the first register.
    Arena pattern;
    for (uint8_t& byte : pattern.bytes) {
      byte = static_cast<uint8_t>(stlf_random());
    }
    const auto pair_differs = [&](const StlfRow& row, const uint8_t* second, bool apart, uint32_t first_float,
                                  uint32_t second_float, size_t alignment, uint32_t mxcsr) -> const char* {
      const Site& site = SITES[row.label];
      CpuState in = random_state_from(&stlf_random);
      in.mxcsr = mxcsr;
      in.gpr[RSP] = arena_at(ARENA_RSP);
      in.gpr[RDI] = arena_at(ARENA_R13 + alignment);
      std::memcpy(in.xmm[row.pair_first].data(), &first_float, sizeof(first_float));
      std::memcpy(in.xmm[row.pair_second].data(), &second_float, sizeof(second_float));
      arena = pattern;
      std::memcpy(arena.bytes.data() + ARENA_RSP, &exit_pad, sizeof(exit_pad));
      const Arena before = arena;
      write_site(site, row.game.data());
      CpuState game_out;
      run(site.address, in, &game_out);
      const Arena game_arena = arena;
      arena = before;
      write_site(site, second);
      CpuState out;
      run(site.address, in, &out);
      if (std::memcmp(game_arena.bytes.data() + ARENA_R13 + alignment, &first_float, sizeof(first_float)) != 0
          || std::memcmp(game_arena.bytes.data() + ARENA_R13 + alignment + 4, &second_float, sizeof(second_float))
                 != 0) {
        return "the pair the game's bytes store";
      }
      if (apart) {
        // unpcklps: the first register's lanes 0 and 1, each followed by the second's.
        std::array<uint8_t, 16> lanes = {};
        std::memcpy(lanes.data(), in.xmm[row.pair_first].data(), 4);
        std::memcpy(lanes.data() + 4, in.xmm[row.pair_second].data(), 4);
        std::memcpy(lanes.data() + 8, in.xmm[row.pair_first].data() + 4, 4);
        std::memcpy(lanes.data() + 12, in.xmm[row.pair_second].data() + 4, 4);
        if (game_out.xmm[row.pair_first] != in.xmm[row.pair_first] || out.xmm[row.pair_first] != lanes) {
          return "the first register (the game's keeps it, ours holds unpcklps's lanes)";
        }
        out.xmm[row.pair_first] = game_out.xmm[row.pair_first];
      }
      if (const char* state = difference(game_out, out, ~uint64_t{0}); state != nullptr) return state;
      if (arena != game_arena) return "the memory";
      return nullptr;
    };
    for (const StlfRow& row : STLF_ROWS) {
      if (row.thunk_float != 0) continue;
      const char* same_differs = nullptr;
      const char* ours_differs = nullptr;
      const auto both = [&](uint32_t first_float, uint32_t second_float, size_t alignment, uint32_t mxcsr) {
        if (same_differs == nullptr) {
          same_differs = pair_differs(row, row.game.data(), false, first_float, second_float, alignment, mxcsr);
        }
        if (ours_differs == nullptr) {
          ours_differs = pair_differs(row, ours_of(row), true, first_float, second_float, alignment, mxcsr);
        }
      };
      for (const uint32_t first_float : FLOAT_EDGES) {
        for (const uint32_t second_float : FLOAT_EDGES) {
          for (const uint32_t mxcsr : mxcsr_states) {
            both(first_float, second_float, ALIGNMENTS[(first_float ^ second_float ^ mxcsr) % 3], mxcsr);
          }
        }
      }
      for (uint32_t count = 0; count < (uint32_t{1} << 14); ++count) {
        both(static_cast<uint32_t>(stlf_random()), static_cast<uint32_t>(stlf_random()), ALIGNMENTS[count % 3],
             mxcsr_states[count % mxcsr_states.size()]);
      }
      write_site(SITES[row.label], row.game.data());
      stlf_expect(row, same_differs, "store-forward: a pair row's game bytes run twice differ in nothing");
      stlf_expect(row, ours_differs,
                  "store-forward: a pair row stores the game's 8 bytes and leaves its state, the first register's "
                  "lanes 1..3 apart, for every pair of the floats' edge classes and 2^14 random pairs in 17 MXCSR "
                  "states");
    }

    // A thunk row: the whole thunk in place, its call pointed at a stub that returns 16 bytes in xmm0 (lanes 1..3 not
    // zero; lane 0 is 1 with no exception masked, so the game's own multiply in front of the window is exact, else a
    // half). rdi = an object whose +0x178 points at the block with the float and whose +0x188 is zero (the thunk's
    // early exit to the check site) or has bit 63 set (the window's path, entered with the sign flag set). rax = the
    // thunk's pad, which lies below 4 GB: a wrong rewrite whose ret pops the push slot goes there, or nowhere.
    // The memory is this run's own, with room below rsp for an exception's frame.
    struct ThunkMemory {
      alignas(64) std::array<uint8_t, 0x8000> bytes = {};
    };
    constexpr size_t THUNK_RSP = 0x7000;
    constexpr size_t THUNK_OBJECT = 0x7100;
    constexpr size_t THUNK_BLOCK = 0x7400;
    constexpr uint64_t THUNK_NEXT = 0x8000000000001000;
    constexpr uint32_t FLOAT_HALF = 0x3f000000;
    constexpr uint32_t MXCSR_FLAG_BITS = 0x3f;
    static ThunkMemory thunk_memory;
    static ThunkMemory thunk_before;
    static ThunkMemory thunk_game;
    for (uint8_t& byte : thunk_before.bytes) {
      byte = static_cast<uint8_t>(stlf_random());
    }
    const auto thunk_at = [&](size_t offset) {
      return reinterpret_cast<uintptr_t>(thunk_memory.bytes.data() + offset);
    };
    // The stub and its 16-byte seed, in code near the game: movaps xmm0, [rip + seed]; ret.
    auto* stub_memory = static_cast<uint8_t*>(api.code_near_game(48));
    if (stub_memory == nullptr) {
      std::printf("FAIL: no code near the game for the thunks' stub\n");
      return 1;
    }
    uint8_t* const seed = stub_memory + ((16 - (reinterpret_cast<uintptr_t>(stub_memory) % 16)) % 16);
    uint8_t* const stub = seed + 16;
    {
      constexpr std::array<uint32_t, 4> SEED = {FLOAT_ONE, 0x40490fdb, 0xc0000000, 0x7fc01234};
      std::memcpy(seed, SEED.data(), sizeof(SEED));
      const std::array<uint8_t, 8> code = {0x0f, 0x28, 0x05, 0xe9, 0xff, 0xff, 0xff, 0xc3};  // rip + 7 - 23 = seed
      std::memcpy(stub, code.data(), code.size());
      FlushInstructionCache(GetCurrentProcess(), stub, code.size());
    }
    const bool pad_low = exit_pad < (uint64_t{1} << 32);
    Expect(pad_low, "store-forward: the thunk's pad lies below 4 GB");
    void* trap = AddVectoredExceptionHandler(1, TrapAnyException);
    // One case on the game's bytes and on `second`. `equal_by_rule`: counted when, with no exception masked, the
    // game's own multiply raises a floating-point exception and the other copy raises the same one (code, MXCSR's
    // flag bits, address): the copies are equal there, since both stopped before the window.
    const auto thunk_differs = [&](const StlfRow& row, const uint8_t* second, bool apart, uint32_t float_bits,
                                   bool window_path, uint32_t mxcsr, uint32_t* equal_by_rule) -> const char* {
      const Site& site = SITES[row.label];
      const uintptr_t thunk = site.address - THUNK_WINDOW;
      CpuState in = random_state_from(&stlf_random);
      in.mxcsr = mxcsr;
      in.gpr[RSP] = thunk_at(THUNK_RSP);
      in.gpr[RAX] = exit_pad;
      in.gpr[RDI] = thunk_at(THUNK_OBJECT);
      const uint64_t block = thunk_at(THUNK_BLOCK);
      const uint64_t next = (window_path ? THUNK_NEXT : 0);
      const uint32_t factor = ((mxcsr == 0) ? FLOAT_ONE : FLOAT_HALF);
      std::memcpy(seed, &factor, sizeof(factor));
      const auto run_copy = [&](const uint8_t* bytes, CpuState* out) {
        thunk_memory = thunk_before;
        std::memcpy(thunk_memory.bytes.data() + THUNK_RSP, &exit_pad, sizeof(exit_pad));
        std::memcpy(thunk_memory.bytes.data() + THUNK_OBJECT + 0x178, &block, sizeof(block));
        std::memcpy(thunk_memory.bytes.data() + THUNK_OBJECT + 0x188, &next, sizeof(next));
        std::memcpy(thunk_memory.bytes.data() + THUNK_BLOCK + row.thunk_float, &float_bits, sizeof(float_bits));
        write_site(site, bytes);
        trap_code = 0;
        trap_armed = true;
        run(thunk, in, out);
        trap_armed = false;
      };
      CpuState game_out;
      run_copy(row.game.data(), &game_out);
      const DWORD game_code = trap_code;
      const uintptr_t game_address = trap_address;
      const uint32_t game_flags = trap_mxcsr & MXCSR_FLAG_BITS;
      thunk_game = thunk_memory;
      CpuState out;
      run_copy(second, &out);
      if (game_code != 0) {
        const bool floating_point =
            game_code == static_cast<DWORD>(STATUS_FLOAT_MULTIPLE_TRAPS)
            || game_code == static_cast<DWORD>(STATUS_FLOAT_MULTIPLE_FAULTS)
            || (game_code >= EXCEPTION_FLT_DENORMAL_OPERAND && game_code <= EXCEPTION_FLT_UNDERFLOW);
        if (mxcsr != 0 || !floating_point || game_address != thunk + THUNK_MULTIPLY) {
          return "an exception on the game's bytes that is not its multiply's with no exception masked";
        }
        if (trap_code != game_code || trap_address != game_address || (trap_mxcsr & MXCSR_FLAG_BITS) != game_flags) {
          return "not the game's exception (its code, address and MXCSR flags)";
        }
        ++*equal_by_rule;
        return nullptr;
      }
      if (trap_code != 0) return "an exception the game's bytes do not raise";
      if (apart && window_path) {
        uint32_t product = 0;
        std::memcpy(&product, game_out.xmm[0].data(), sizeof(product));
        if (game_out.gpr[RAX] != ((uint64_t{product} << 32) | exit_pad) || out.gpr[RAX] != block) {
          return "rax (the game's pops its low half and the product, ours leaves the block's address)";
        }
        out.gpr[RAX] = game_out.gpr[RAX];
        // The push slot's upper dword: the game's holds its product, ours the float stored before the call. Its
        // lower dword is the pushed rax's in both.
        if (std::memcmp(thunk_memory.bytes.data() + THUNK_RSP - 4, &float_bits, sizeof(float_bits)) != 0) {
          return "the push slot's upper dword (ours keeps the float stored before the call)";
        }
        std::memcpy(thunk_memory.bytes.data() + THUNK_RSP - 4, thunk_game.bytes.data() + THUNK_RSP - 4, 4);
      }
      if (const char* state = difference(game_out, out, ~uint64_t{0}); state != nullptr) return state;
      if (thunk_memory.bytes != thunk_game.bytes) return "the memory";
      return nullptr;
    };
    for (const StlfRow& row : STLF_ROWS) {
      if (row.thunk_float == 0 || !pad_low) continue;
      const Site& site = SITES[row.label];
      uint8_t* const call_field = at(site.address - THUNK_WINDOW + THUNK_CALL_FIELD);
      std::array<uint8_t, 4> game_call = {};
      std::memcpy(game_call.data(), call_field, game_call.size());
      const auto to_stub = static_cast<int32_t>(reinterpret_cast<intptr_t>(stub)
                                                - reinterpret_cast<intptr_t>(call_field + game_call.size()));
      std::memcpy(call_field, &to_stub, sizeof(to_stub));
      FlushInstructionCache(GetCurrentProcess(), call_field, game_call.size());
      const char* same_differs = nullptr;
      const char* ours_differs = nullptr;
      // With no exception masked: the cases the rule above made equal, on each pair of copies, and the window's-path
      // cases that reached the window on ours.
      uint32_t same_by_rule = 0;
      uint32_t ours_by_rule = 0;
      uint32_t masked_by_rule = 0;
      uint32_t stopped_edges = 0;
      uint32_t reached = 0;
      // One bit a state of mxcsr_states: a window's-path case of it ran to the end on ours.
      uint32_t reached_states = 0;
      const auto both = [&](uint32_t float_bits, bool window_path, size_t state) {
        const uint32_t mxcsr = mxcsr_states[state];
        uint32_t* const same_count = ((mxcsr == 0) ? &same_by_rule : &masked_by_rule);
        uint32_t* const ours_count = ((mxcsr == 0) ? &ours_by_rule : &masked_by_rule);
        const uint32_t ours_before = *ours_count;
        if (same_differs == nullptr) {
          same_differs = thunk_differs(row, row.game.data(), false, float_bits, window_path, mxcsr, same_count);
        }
        if (ours_differs == nullptr) {
          ours_differs = thunk_differs(row, ours_of(row), true, float_bits, window_path, mxcsr, ours_count);
          if (ours_differs != nullptr && trap_code != 0) {
            std::printf("    exception %#lx at %#zx, float %#x\n", trap_code, trap_address, float_bits);
          }
          if (window_path && ours_differs == nullptr && *ours_count == ours_before) {
            reached += ((mxcsr == 0) ? 1 : 0);
            reached_states |= 1U << state;
          }
        }
      };
      for (const uint32_t float_bits : FLOAT_EDGES) {
        // A denormal or a signalling NaN: the multiply's two exceptions when none is masked.
        const uint32_t magnitude = float_bits & 0x7fffffff;
        if ((magnitude != 0 && magnitude < 0x00800000) || (magnitude > 0x7f800000 && magnitude < 0x7fc00000)) {
          ++stopped_edges;
        }
        for (size_t state = 0; state < mxcsr_states.size(); ++state) {
          both(float_bits, true, state);
          both(float_bits, false, state);
        }
      }
      for (uint32_t count = 0; count < (uint32_t{1} << 12); ++count) {
        // Normal floats only: the edge classes above are the counted ones.
        both((static_cast<uint32_t>(stlf_random()) & 0x80ffffff) | 0x3f000000, (count & 7) != 0,
             count % mxcsr_states.size());
      }
      write_site(site, row.game.data());
      std::memcpy(call_field, game_call.data(), game_call.size());
      FlushInstructionCache(GetCurrentProcess(), call_field, game_call.size());
      std::printf("    %s: with no exception masked %u cases equal by the multiply's exception (the game's bytes twice "
                  "%u, edges that raise one %u), %u reached the window; %u with exceptions masked; states that "
                  "reached the window %#x\n",
                  LABEL_WORDS[row.label], ours_by_rule, same_by_rule, stopped_edges, reached, masked_by_rule,
                  reached_states);
      stlf_expect(row, same_differs, "store-forward: a thunk's game bytes run twice differ in nothing");
      stlf_expect(row, ours_differs,
                  "store-forward: a thunk leaves the game's state on both of its paths, rax and the push slot apart, "
                  "for every edge class of its float and 2^12 random floats in 17 MXCSR states; no exception but the "
                  "game's own");
      Expect(masked_by_rule == 0 && same_by_rule == stopped_edges && ours_by_rule == stopped_edges && reached != 0,
             "store-forward: with no exception masked exactly the denormal and signalling floats stop at the game's "
             "multiply, on both copies alike, and the others reach the window; with exceptions masked none stops");
      Expect(reached_states == (1U << mxcsr_states.size()) - 1,
             "store-forward: a thunk's window is reached in every one of the 17 MXCSR states");
    }
    RemoveVectoredExceptionHandler(trap);

    // The element copy (COPY_ROWS): the generated rows are the design's, one group whose sites follow each other.
    // Then the function's end from the two instructions that make rdx the element's address to its ret, on the game's
    // four sites and on ours from the same state and memory: r14 = the 20 bytes to copy, rax + rcx*4 = the element,
    // r15 = the list whose size the check site counts. Apart, and exactly: rdx (the game's leaves the last 8 bytes it
    // copied, ours the last 4) and xmm0 (the game's leaves the third float with zeros above, ours does not touch it).
    {
      bool rows_right = true;
      for (size_t index = 0; index < COPY_ROWS.size(); ++index) {
        const StlfRow& row = COPY_ROWS[index];
        const Site& site = SITES[row.label];
        const auto patch = std::ranges::find(CODE_PATCHES, row.label, &CodePatch::label);
        rows_right = rows_right && row.label == COPY_ROWS[0].label + index && site.address == row.address
                     && site.length == row.length && site.kind == SITE_PATCH && site.row == ROW_GAME_CODE
                     && site.group == COPY_ROWS[0].label
                     && std::equal(row.game.begin(), row.game.begin() + row.length, site.window.data() + SITE_MARGIN)
                     && patch != CODE_PATCHES.end()
                     && std::equal(row.ours.begin(), row.ours.begin() + row.length, patch->bytes.begin())
                     && SITES[row.label + 1].address == row.address + row.length;
      }
      const StlfRow& last = COPY_ROWS.back();
      const Site& closer = SITES[last.closer];
      Expect(rows_right && last.closer == last.label + 1 && closer.length == last.closer_length
                 && closer.kind == SITE_CHECK && closer.row == ROW_GAME_CODE && closer.group == COPY_ROWS[0].label
                 && std::equal(last.closer_game.begin(), last.closer_game.begin() + last.closer_length,
                               closer.window.data() + SITE_MARGIN)
                 && COPY_ROWS[0].address + 42 == closer.address,
             "store-forward: the element copy's four rows, the bytes written and the check site behind them are the "
             "design's, one group");
      const auto write_copy = [&](bool ours) {
        for (const StlfRow& row : COPY_ROWS) {
          write_site(SITES[row.label], (ours ? ours_of(row) : row.game.data()));
        }
      };
      // One copy on the game's sites and on the second set (`ours`: the plugin's, else the game's again). `stored`:
      // the element has an address; else rax + rcx*4 is 0 and the function skips the copy, on both alike.
      const auto copy_differs = [&](bool ours, bool stored, const std::array<uint8_t, COPY_ELEMENT_BYTES>& bytes,
                                    size_t source_alignment, size_t element_alignment,
                                    uint32_t mxcsr) -> const char* {
        CpuState in = random_state_from(&stlf_random);
        in.mxcsr = mxcsr;
        in.gpr[RSP] = arena_at(ARENA_RSP);
        in.gpr[R14] = arena_at(ARENA_R13 + source_alignment);
        in.gpr[R15] = arena_at(ARENA_INPUT);
        in.gpr[RCX] &= 0xffffff;
        in.gpr[RAX] = (stored ? arena_at(ARENA_ROW + element_alignment) : 0) - (in.gpr[RCX] * 4);
        arena = pattern;
        std::memcpy(arena.bytes.data() + ARENA_R13 + source_alignment, bytes.data(), bytes.size());
        std::memcpy(arena.bytes.data() + ARENA_RSP + COPY_FRAME_BYTES, &exit_pad, sizeof(exit_pad));
        const Arena before = arena;
        write_copy(false);
        CpuState game_out;
        run(COPY_ENTRY, in, &game_out);
        const Arena game_arena = arena;
        arena = before;
        write_copy(ours);
        CpuState out;
        run(COPY_ENTRY, in, &out);
        if (stored
            && std::memcmp(game_arena.bytes.data() + ARENA_ROW + element_alignment, bytes.data(), bytes.size()) != 0) {
          return "the element the game's bytes copy";
        }
        if (!stored
            && std::memcmp(game_arena.bytes.data() + ARENA_ROW, before.bytes.data() + ARENA_ROW, ARENA_R13 - ARENA_ROW)
                   != 0) {
          return "the game's bytes without an element (nothing is copied)";
        }
        if (ours && stored) {
          uint64_t last_eight = 0;
          std::memcpy(&last_eight, bytes.data() + 0x0c, sizeof(last_eight));
          if (game_out.gpr[RDX] != last_eight || out.gpr[RDX] != (last_eight >> 32)) {
            return "rdx (the game's leaves the last 8 bytes it copied, ours the last 4)";
          }
          std::array<uint8_t, 16> third_float = {};
          std::memcpy(third_float.data(), bytes.data() + 8, 4);
          if (game_out.xmm[0] != third_float || out.xmm[0] != in.xmm[0]) {
            return "xmm0 (the game's leaves the third float, ours does not touch it)";
          }
          out.gpr[RDX] = game_out.gpr[RDX];
          out.xmm[0] = game_out.xmm[0];
        }
        if (const char* state = difference(game_out, out, ~uint64_t{0}); state != nullptr) return state;
        if (arena != game_arena) return "the memory";
        return nullptr;
      };
      const char* same_differs = nullptr;
      const char* ours_differs = nullptr;
      const auto both = [&](bool stored, const std::array<uint8_t, COPY_ELEMENT_BYTES>& bytes, uint32_t count,
                            uint32_t mxcsr) {
        if (same_differs == nullptr) {
          same_differs = copy_differs(false, stored, bytes, ALIGNMENTS[count % 3], ALIGNMENTS[(count / 3) % 3], mxcsr);
        }
        if (ours_differs == nullptr) {
          ours_differs = copy_differs(true, stored, bytes, ALIGNMENTS[count % 3], ALIGNMENTS[(count / 3) % 3], mxcsr);
        }
      };
      std::array<uint8_t, COPY_ELEMENT_BYTES> element = {};
      uint32_t count = 0;
      // Each float edge class in each of the element's five dwords, the others random.
      for (const uint32_t edge : FLOAT_EDGES) {
        for (size_t dword = 0; dword < COPY_ELEMENT_BYTES / 4; ++dword) {
          for (const uint32_t mxcsr : mxcsr_states) {
            for (uint8_t& byte : element) {
              byte = static_cast<uint8_t>(stlf_random());
            }
            std::memcpy(element.data() + (dword * 4), &edge, sizeof(edge));
            both(true, element, count++, mxcsr);
          }
        }
      }
      for (; count < (uint32_t{1} << 14); ++count) {
        for (uint8_t& byte : element) {
          byte = static_cast<uint8_t>(stlf_random());
        }
        both((count & 31) != 0, element, count, mxcsr_states[count % mxcsr_states.size()]);
      }
      write_copy(false);
      stlf_expect(COPY_ROWS[0], same_differs, "store-forward: the element copy's game bytes run twice differ in nothing");
      stlf_expect(COPY_ROWS[0], ours_differs,
                  "store-forward: the element copy stores the game's 20 bytes and leaves its state, rdx and xmm0 "
                  "apart, for every float edge class in each dword and 2^14 random elements in 17 MXCSR states; "
                  "without an element both skip it alike");
    }
  }
  if (stlf_mutant != nullptr) {
    std::printf("%s: %d checks, %d failure(s) (mutant %ls: the later cases are not run)\n",
                ((failures == 0) ? "PASS" : "FAIL"), checks, failures, argv[4]);
    return failures;
  }
  // The square root sites (sites.h SQRT_CALLS, SQRT_TAIL_JUMPS; game_code.hpp's bytes). The first call site and the
  // first tail jump's site run in place with the plugin's bytes, written here: xmm0 is the square root by the rules
  // (not by any library's function), and nothing else changes. The other sites get the same bytes (elf_sites_test
  // checks every site's game bytes). Then the plugin's own step, through the DLL's init and game start.
  std::printf("  the square root sites\n");
  const SqrtMutant* sqrt_mutant = nullptr;
  if (argc > 4 && std::wcscmp(argv[3], L"-mutant") == 0) {
    const std::wstring_view name = argv[4];
    const auto known = std::ranges::find_if(SQRT_MUTANTS, [name](const SqrtMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    if (known != SQRT_MUTANTS.end()) {
      sqrt_mutant = &*known;
      std::printf("  mutant %s is in\n", sqrt_mutant->name);
    }
  }
  {
    const SqrtReferenceError reference_error =
        ((sqrt_mutant != nullptr) ? sqrt_mutant->reference : SQRT_REFERENCE_RIGHT);
    constexpr uint32_t MXCSR_DAZ = 0x40;
    constexpr uint32_t MXCSR_ROUNDING = 0x6000;
    constexpr uint32_t MXCSR_FLAGS = 0x3f;
    constexpr uint32_t SIGN = 0x80000000;
    constexpr uint32_t INFINITY_BITS = 0x7f800000;
    constexpr uint32_t QUIET_BIT = 0x00400000;
    constexpr uint32_t DEFAULT_NAN = 0xffc00000;
    constexpr uint8_t BELOW_RSP_FILL = 0xa5;
    constexpr size_t BELOW_RSP_BYTES = 64;
    // A positive finite input's root: sqrtsd of the float as a double, rounded to a float, under the run's own MXCSR.
    // Rounding twice gives the correctly rounded float here in every rounding mode (Figueroa, "When is double
    // rounding innocuous?", SIGNUM Newsletter 30(3), 1995: a double holds 53 >= 2 x 24 + 2 bits; a directed mode
    // applied twice is that mode once). cvtss2sd xmm1, xmm0; sqrtsd xmm1, xmm1; cvtsd2ss xmm1, xmm1; jmp exit pad
    constexpr std::array<uint8_t, 12> ROOT_BY_DOUBLE = {0xf3, 0x0f, 0x5a, 0xc8, 0xf2, 0x0f,
                                                        0x51, 0xc9, 0xf2, 0x0f, 0x5a, 0xc9};
    auto* root_by_double = static_cast<uint8_t*>(api.code_near_game(ROOT_BY_DOUBLE.size() + 5));
    std::memcpy(root_by_double, ROOT_BY_DOUBLE.data(), ROOT_BY_DOUBLE.size());
    jump_to_exit(root_by_double + ROOT_BY_DOUBLE.size());
    FlushInstructionCache(GetCurrentProcess(), root_by_double, ROOT_BY_DOUBLE.size() + 5);
    // xmm0's low float after sqrtss xmm0, xmm0, by the rules (Intel SDM Vol. 2B SQRTSS; Vol. 1 4.8.3.5 NaN rules,
    // 4.8.3.7 the default NaN, 10.2.3.4 DAZ; IEEE 754-2019 5.4.1): a NaN quieted with its sign and payload; a zero as
    // it is, and a denormal as a zero of its sign with DAZ; below zero the default NaN; infinity itself; else the
    // correctly rounded root.
    const auto root_bits = [&](uint32_t bits, uint32_t mxcsr) {
      const uint32_t magnitude = bits & ~SIGN;
      if (magnitude > INFINITY_BITS) {
        const bool quiet = (bits & QUIET_BIT) != 0;
        if (quiet && reference_error == SQRT_QUIET_NAN_DEFAULT) return DEFAULT_NAN;
        if (!quiet && reference_error == SQRT_SIGNALING_NAN_KEPT) return bits;
        return bits | QUIET_BIT;
      }
      const bool denormal = magnitude != 0 && magnitude < 0x00800000;
      const bool denormals_are_zero =
          ((mxcsr & MXCSR_DAZ) != 0 && reference_error != SQRT_DAZ_IGNORED) || reference_error == SQRT_DENORMALS_FLUSHED;
      if (magnitude == 0 || (denormal && denormals_are_zero)) {
        return (reference_error == SQRT_MINUS_ZERO_PLUS) ? 0U : (bits & SIGN);
      }
      if (bits != magnitude) {
        if (magnitude == INFINITY_BITS && reference_error == SQRT_MINUS_INFINITY_KEPT) return bits;
        return (reference_error == SQRT_NEGATIVE_POSITIVE_NAN) ? (DEFAULT_NAN & ~SIGN) : DEFAULT_NAN;
      }
      if (magnitude == INFINITY_BITS) {
        return (reference_error == SQRT_INFINITY_LARGEST) ? (INFINITY_BITS - 1) : bits;
      }
      CpuState in;
      CpuState out;
      in.mxcsr = mxcsr;
      if (reference_error == SQRT_ROUND_NEAREST) {
        in.mxcsr &= ~MXCSR_ROUNDING;
      }
      if (reference_error == SQRT_DAZ_IGNORED) {
        in.mxcsr &= ~MXCSR_DAZ;
      }
      Arena root_stack;
      in.gpr[RSP] = reinterpret_cast<uint64_t>(root_stack.bytes.data() + ARENA_RSP);
      std::memcpy(in.xmm[0].data(), &bits, sizeof(bits));
      run(reinterpret_cast<uintptr_t>(root_by_double), in, &out);
      uint32_t root = 0;
      std::memcpy(&root, out.xmm[1].data(), sizeof(root));
      return root;
    };
    // The two sites with the bytes under test, each followed by a jump to the exit pad, and the exit pad's address
    // on the stack: the call site's bytes fall into the jump with rsp as it was, the tail jump's ret takes the
    // address and leaves rsp 8 higher. Bytes that end the other way (a ret at the call site, none at the tail
    // jump's) still come back, with the wrong rsp.
    struct SqrtSite {
      const char* word = nullptr;
      uint32_t address = 0;
      std::array<uint8_t, 5> bytes = {};
      uint64_t stack_taken = 0;
      std::array<uint8_t, 10> game = {};
      uint32_t root_differs = 0;
      uint32_t state_differs = 0;
    };
    std::array<SqrtSite, 2> sqrt_sites = {{
        {.word = "call", .address = SQRT_CALLS.front(), .bytes = game_code::SQRT_CALL_BYTES},
        {.word = "tail jump", .address = SQRT_TAIL_JUMPS.front(), .bytes = game_code::SQRT_TAIL_BYTES, .stack_taken = 8},
    }};
    if (sqrt_mutant != nullptr && sqrt_mutant->size != 0) {
      sqrt_sites[sqrt_mutant->tail_jump ? 1 : 0].bytes = sqrt_mutant->bytes;
    }
    for (SqrtSite& site : sqrt_sites) {
      std::memcpy(site.game.data(), at(site.address), site.game.size());
      std::memcpy(at(site.address), site.bytes.data(), site.bytes.size());
      jump_to_exit(at(site.address + site.bytes.size()));
      FlushInstructionCache(GetCurrentProcess(), at(site.address), site.game.size());
    }
    Arena stack;
    stack.bytes.fill(BELOW_RSP_FILL);
    uint8_t* stack_top = stack.bytes.data() + ARENA_RSP;
    std::memcpy(stack_top, &exit_pad, sizeof(exit_pad));
    // Every register a sentinel of its own; xmm0's upper lanes and the input are each run's.
    CpuState sentinels;
    for (size_t number = 0; number < 16; ++number) {
      sentinels.gpr[number] = 0x0123456789abcdefULL * (number + 3);
      sentinels.xmm[number].fill(static_cast<uint8_t>(0x30 + number));
    }
    sentinels.gpr[RSP] = reinterpret_cast<uint64_t>(stack_top);
    // CF AF SF set, then PF ZF OF.
    constexpr std::array<uint64_t, 2> FLAG_PATTERNS = {0x091, 0x844};
    constexpr uint64_t DIRECTION_FLAG = 0x400;
    constexpr std::array<uint32_t, 25> SQRT_EDGES = {
        0x00000000, 0x80000000, 0x00000001, 0x80000001, 0x007fffff, 0x807fffff, 0x00800000, 0x80800000, 0x3f800000,
        0xbf800000, 0x7f7fffff, 0xff7fffff, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000, 0x7fc12345, 0xffc12345,
        0x7fffffff, 0xffffffff, 0x7f800001, 0xff800001, 0x7f812345, 0xff812345, 0x3f800001};
    // xorshift128+ (Vigna, "Further scramblings of Marsaglia's xorshift generators", 2017), its seed printed.
    std::array<uint64_t, 2> xorshift = {0x1209c6005eed0001ULL, 0x9e3779b97f4a7c15ULL};
    std::printf("    sqrt: xorshift128+ seed %#llx %#llx\n", xorshift[0], xorshift[1]);
    const auto next_random = [&xorshift] {
      uint64_t first = xorshift[0];
      const uint64_t second = xorshift[1];
      xorshift[0] = second;
      first ^= first << 23;
      xorshift[1] = first ^ second ^ (first >> 17) ^ (second >> 26);
      return xorshift[1] + second;
    };
    const std::array<uint16_t, 3> x87_before = x87_state();
    constexpr uint32_t RANDOM_INPUTS = uint32_t{1} << 20;
    for (uint32_t count = 0; count < SQRT_EDGES.size() + RANDOM_INPUTS; ++count) {
      const uint64_t random_low = next_random();
      const uint64_t random_high = next_random();
      const uint32_t bits =
          ((count < SQRT_EDGES.size()) ? SQRT_EDGES[count] : static_cast<uint32_t>(random_low));
      CpuState in = sentinels;
      std::memcpy(in.xmm[0].data(), &bits, sizeof(bits));
      std::memcpy(in.xmm[0].data() + 4, reinterpret_cast<const uint8_t*>(&random_low) + 4, 4);
      std::memcpy(in.xmm[0].data() + 8, &random_high, sizeof(random_high));
      in.flags = 0x202 | FLAG_PATTERNS[count & 1];
      // The 16 masked control states: four rounding modes, DAZ, FTZ.
      for (uint32_t state = 0; state < 16; ++state) {
        in.mxcsr = MXCSR_DEFAULT | ((state & 3) << 13) | (((state & 4) != 0) ? MXCSR_DAZ : 0)
                   | (((state & 8) != 0) ? 0x8000U : 0);
        CpuState expected = in;
        const uint32_t root = root_bits(bits, in.mxcsr);
        std::memcpy(expected.xmm[0].data(), &root, sizeof(root));
        if (reference_error == SQRT_UPPER_LANES_ZERO) {
          std::fill(expected.xmm[0].begin() + 4, expected.xmm[0].end(), uint8_t{0});
        }
        for (SqrtSite& site : sqrt_sites) {
          CpuState out;
          run(site.address, in, &out);
          if (out.xmm[0] != expected.xmm[0]) {
            ++site.root_differs;
          }
          // The thunk itself pushes the run's flags right below rsp; the stack's other bytes stay.
          uint64_t pushed_flags = 0;
          std::memcpy(&pushed_flags, stack_top - sizeof(pushed_flags), sizeof(pushed_flags));
          uint64_t return_address = 0;
          std::memcpy(&return_address, stack_top, sizeof(return_address));
          expected.gpr[RSP] = in.gpr[RSP] + site.stack_taken;
          const bool state_kept =
              out.gpr == expected.gpr
              && ((out.flags ^ in.flags) & (ARITHMETIC_FLAGS | DIRECTION_FLAG)) == 0
              && (out.mxcsr & ~MXCSR_FLAGS) == in.mxcsr
              && std::equal(out.xmm.begin() + 1, out.xmm.end(), in.xmm.begin() + 1) && pushed_flags == in.flags
              && return_address == exit_pad
              && std::all_of(stack_top - BELOW_RSP_BYTES, stack_top - sizeof(pushed_flags),
                             [](uint8_t byte) { return byte == BELOW_RSP_FILL; });
          if (!state_kept) {
            ++site.state_differs;
          }
        }
      }
    }
    const bool x87_kept = x87_state() == x87_before;
    for (const SqrtSite& site : sqrt_sites) {
      std::memcpy(at(site.address), site.game.data(), site.game.size());
      FlushInstructionCache(GetCurrentProcess(), at(site.address), site.game.size());
      std::printf(
          "    sqrt %s %#x: 2^20 random inputs and %zu edges in 16 MXCSR states, %u roots differ, %u states "
          "differ\n",
          site.word, site.address, SQRT_EDGES.size(), site.root_differs, site.state_differs);
    }
    Expect(sqrt_sites[0].root_differs == 0 && sqrt_sites[1].root_differs == 0,
           "sqrt: xmm0 behind each site's bytes is the rules' square root in its low float with its upper lanes kept, "
           "for 2^20 random inputs and every edge class in the 16 masked MXCSR states");
    Expect(sqrt_sites[0].state_differs == 0 && sqrt_sites[1].state_differs == 0 && x87_kept,
           "sqrt: each site's bytes leave every other register, the flags, MXCSR's control bits, the x87 state and "
           "the stack as they were; the call site's keep rsp, the tail jump's return through the address on the stack");
  }
  if (sqrt_mutant != nullptr) {
    std::printf("%s: %d checks, %d failure(s) (mutant %ls: the later runs are not run)\n",
                ((failures == 0) ? "PASS" : "FAIL"), checks, failures, argv[4]);
    return failures;
  }
  {
    // The plugin's step (main.cpp, the game code row's last write) and its check at the game's start, through copies
    // of the built DLL.
    const auto shim_offset = sqrt_function - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    // A log line that starts and ends so (the step's line holds its time in between).
    const auto logged_like = [](const std::string& start, const std::string& end) {
      const std::shared_lock lock(log_mutex);
      return std::ranges::any_of(log_lines, [&](const std::string& line) {
        return line.size() >= start.size() + end.size() && line.starts_with(start) && line.ends_with(end);
      });
    };
    const auto text = [](const char* format, auto... values) {
      char line[192];
      std::snprintf(line, sizeof(line), format, values...);
      return std::string(line);
    };
    // The sites that hold the plugin's bytes, or the game's.
    const auto sqrt_sites_with = [&](bool ours) {
      size_t count = 0;
      for (const uint32_t address : SQRT_CALLS) {
        const auto bytes = (ours ? game_code::SQRT_CALL_BYTES : sqrt_game_bytes(0xe8, address));
        if (std::memcmp(at(address), bytes.data(), bytes.size()) == 0) {
          ++count;
        }
      }
      for (const uint32_t address : SQRT_TAIL_JUMPS) {
        const auto bytes = (ours ? game_code::SQRT_TAIL_BYTES : sqrt_game_bytes(0xe9, address));
        if (std::memcmp(at(address), bytes.data(), bytes.size()) == 0) {
          ++count;
        }
      }
      return count;
    };
    const auto none_written = [&] { return sqrt_sites_with(true) == 0 && sqrt_sites_with(false) == SQRT_SITE_COUNT; };
    const auto start_lines_clear = [&](const Plugin& plugin) {
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      plugin.game_started(&api);
    };

    std::printf("  sqrt: every site in\n");
    {
      write_ini(true, true);
      const auto [plugin, result] = init_case(L"sqrt_all", 0);
      Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                 && logged_like(text("renodx_attila64: game code: sqrt sites %zu of %zu written in ", SQRT_SITE_COUNT,
                                     SQRT_SITE_COUNT),
                                text(" us, shim attila64+%#zx", shim_offset))
                 && !Logged("not the game's bytes") && !Logged("sqrt sites not written") && !Logged("game code differs"),
             "sqrt: the row in as without the step, the step's line with every site and the loader's function, no "
             "code line");
      size_t next_index = 0;
      bool next_kept = true;
      for (const auto& sites : {std::span<const uint32_t>(SQRT_CALLS), std::span<const uint32_t>(SQRT_TAIL_JUMPS)}) {
        for (const uint32_t address : sites) {
          next_kept = next_kept && *at(address + game_code::SQRT_CALL_BYTES.size()) == sqrt_next_bytes[next_index];
          ++next_index;
        }
      }
      Expect(sqrt_sites_with(true) == SQRT_SITE_COUNT && next_kept
                 && std::ranges::all_of(SQRT_DROPPED,
                                        [&](uint32_t address) {
                                          return std::memcmp(at(address), sqrt_game_bytes(0xe8, address).data(),
                                                             game_code::SQRT_CALL_BYTES.size())
                                                 == 0;
                                        }),
             "sqrt: each call site holds sqrtss, each tail jump's site sqrtss and ret, the byte behind each is the "
             "game's, and the dropped sites keep the game's call");
      if (plugin.game_started != nullptr) {
        start_lines_clear(plugin);
        Expect(logged_line(text("renodx_attila64: game started: sqrt sites %zu of %zu unchanged", SQRT_SITE_COUNT,
                                SQRT_SITE_COUNT))
                   && !Logged("sqrt sites changed") && plugin.block->rows_changed.load() == 0,
               "sqrt: game start finds every written site unchanged");
        // A written site another writer changed: said, and the row stays (each site stands alone).
        *at(SQRT_CALLS[7]) ^= 1;
        start_lines_clear(plugin);
        *at(SQRT_CALLS[7]) ^= 1;
        Expect(logged_line(text("renodx_attila64: game code: sqrt sites changed after we wrote them (%zu of %zu, slot "
                                "kept)",
                                SQRT_SITE_COUNT - 1, SQRT_SITE_COUNT))
                   && logged_line(text("renodx_attila64: game started: sqrt sites %zu of %zu unchanged",
                                       SQRT_SITE_COUNT - 1, SQRT_SITE_COUNT))
                   && plugin.block->rows_changed.load() == 0,
               "sqrt: game start says a changed site and leaves the row in");
        // The import's slot moved out of the loader's image: every written site now differs from what the game
        // would call, and the row counts as changed.
        const auto elsewhere = reinterpret_cast<uintptr_t>(at(SQRT_PLT));
        std::memcpy(at(SQRT_GOT), &elsewhere, sizeof(elsewhere));
        start_lines_clear(plugin);
        std::memcpy(at(SQRT_GOT), &sqrt_function, sizeof(sqrt_function));
        Expect(logged_line(text("renodx_attila64: game code: sqrt sites changed after we wrote them (%zu of %zu, slot "
                                "moved)",
                                SQRT_SITE_COUNT, SQRT_SITE_COUNT))
                   && (plugin.block->rows_changed.load() & GAME_CODE) != 0,
               "sqrt: game start says a moved slot and counts the row as changed");
      }
    }

    std::printf("  sqrt: one site not the game's\n");
    {
      write_ini(true, true);
      constexpr uint32_t CHANGED = SQRT_CALLS[3];
      const auto [plugin, result] = init_case(L"sqrt_one_changed", CHANGED + 1);
      Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                 && logged_like(text("renodx_attila64: game code: sqrt sites %zu of %zu written in ",
                                     SQRT_SITE_COUNT - 1, SQRT_SITE_COUNT),
                                text(" us, 1 not the game's bytes (first at %#x), shim attila64+%#zx", CHANGED,
                                     shim_offset))
                 && sqrt_sites_with(true) == SQRT_SITE_COUNT - 1 && sqrt_sites_with(false) == 0
                 && *at(CHANGED) == 0xe8 && (*at(CHANGED + 1) ^ 1) == sqrt_game_bytes(0xe8, CHANGED)[1],
             "sqrt: a site with other bytes is skipped, counted and named; every other site is written");
      if (plugin.game_started != nullptr) {
        start_lines_clear(plugin);
        Expect(logged_line(text("renodx_attila64: game started: sqrt sites %zu of %zu unchanged", SQRT_SITE_COUNT - 1,
                                SQRT_SITE_COUNT - 1))
                   && !Logged("sqrt sites changed") && plugin.block->rows_changed.load() == 0,
               "sqrt: game start counts against the sites that were written");
      }
    }

    std::printf("  sqrt: the first check\n");
    {
      write_ini(true, true);
      const auto [plugin, result] = init_case(L"sqrt_plt_changed", SQRT_PLT + 2);
      Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                 && logged_line("renodx_attila64: game code: sqrt sites not written (sqrtf's PLT entry or slot is not "
                                "the loader's)")
                 && none_written(),
             "sqrt: a PLT entry with other bytes: its line, nothing written");
      if (plugin.game_started != nullptr) {
        start_lines_clear(plugin);
        Expect(!Logged("sqrt sites"), "sqrt: nothing written, no line at game start");
      }
    }
    {
      write_ini(true, true);
      sqrt_function = reinterpret_cast<uintptr_t>(at(SQRT_PLT));
      const auto [plugin, result] = init_case(L"sqrt_slot_elsewhere", 0);
      sqrt_function = reinterpret_cast<uintptr_t>(&LoaderSqrt);
      Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                 && logged_line("renodx_attila64: game code: sqrt sites not written (sqrtf's PLT entry or slot is not "
                                "the loader's)")
                 && none_written(),
             "sqrt: a slot that points outside the loader's image: its line, nothing written");
    }
    struct WrongSqrt {
      const wchar_t* folder = nullptr;
      float(ATTILA64_GAME_CALL* function)(float) noexcept = nullptr;
      const char* line = nullptr;
    };
    for (const WrongSqrt& wrong : {
             WrongSqrt{L"sqrt_positive_nan", &SqrtPositiveNan,
                       "renodx_attila64: game code: sqrt sites not written (the loader's sqrtf gives 0x7fc00000 for "
                       "0xbf800000, sqrtss 0xffc00000)"},
             WrongSqrt{L"sqrt_signaling_kept", &SqrtSignalingKept,
                       "renodx_attila64: game code: sqrt sites not written (the loader's sqrtf gives 0x7f812345 for "
                       "0x7f812345, sqrtss 0x7fc12345)"},
             WrongSqrt{L"sqrt_plus_zero", &SqrtPlusZero,
                       "renodx_attila64: game code: sqrt sites not written (the loader's sqrtf gives 0 for "
                       "0x80000000, sqrtss 0x80000000)"},
         }) {
      write_ini(true, true);
      sqrt_function = reinterpret_cast<uintptr_t>(wrong.function);
      const auto [plugin, result] = init_case(wrong.folder, 0);
      sqrt_function = reinterpret_cast<uintptr_t>(&LoaderSqrt);
      Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && logged_line(wrong.line) && none_written(),
             "sqrt: a loader's function that does not answer as sqrtss: the probe's line with its input, nothing "
             "written");
    }

    std::printf("  sqrt: value 0, and the row refused\n");
    {
      write_ini(true, false);
      const auto [plugin, result] = init_case(L"sqrt_value_0", 0);
      Expect(result == 0
                 && logged_line(text("renodx_attila64: game code: sqrt sites %zu of %zu checked (value 0)",
                                     SQRT_SITE_COUNT, SQRT_SITE_COUNT))
                 && none_written(),
             "sqrt: with the value 0 the sites are counted, none written");
      if (plugin.game_started != nullptr) {
        start_lines_clear(plugin);
        Expect(!Logged("sqrt sites"), "sqrt: value 0, no line at game start");
      }
    }
    std::printf("  sqrt: its own value key, 0 and 1\n");
    for (const bool in_place : {false, true}) {
      write_ini(true, true);
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SQRT_IN_PLACE, (in_place ? L"1" : L"0"), ini_path.c_str());
      const auto [plugin, result] = init_case((in_place ? L"sqrt_key_1" : L"sqrt_key_0"), 0);
      if (in_place) {
        Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                   && logged_like(text("renodx_attila64: game code: sqrt sites %zu of %zu written in ", SQRT_SITE_COUNT,
                                       SQRT_SITE_COUNT),
                                  text(" us, shim attila64+%#zx", shim_offset))
                   && sqrt_sites_with(true) == SQRT_SITE_COUNT,
               "sqrt: SqrtInPlace 1 writes every site, as without the key");
      } else {
        Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                   && logged_line(text("renodx_attila64: game code: sqrt sites %zu of %zu checked (SqrtInPlace 0)",
                                       SQRT_SITE_COUNT, SQRT_SITE_COUNT))
                   && !Logged("sqrt sites not written") && none_written(),
               "sqrt: SqrtInPlace 0 counts the sites and writes none: each still calls the loader's function, the row "
               "in");
      }
      if (plugin.game_started != nullptr) {
        start_lines_clear(plugin);
        const bool start_line = logged_line(text("renodx_attila64: game started: sqrt sites %zu of %zu unchanged",
                                                 SQRT_SITE_COUNT, SQRT_SITE_COUNT));
        Expect((in_place ? start_line : !Logged("sqrt sites")) && plugin.block->rows_changed.load() == 0,
               "sqrt: game start checks the written sites with SqrtInPlace 1, and says nothing with 0");
      }
    }
    {
      // Every group of the row out but the list sort's windows, which are only checked (their key 0, write_ini) and
      // hold no row (the loader refuses each patch): the row is out before the step.
      write_ini(true, true);
      refused_patch = [](uintptr_t) { return true; };
      const auto [plugin, result] = init_case(L"sqrt_row_refused", 0);
      refused_patch = nullptr;
      Expect(result == 0 && rows_are(plugin, 0, GAME_CODE, GAME_CODE) && !Logged("sqrt sites") && none_written(),
             "sqrt: with every written group of the row out the step does not run: no line, nothing written");
    }
    {
      // One group out (the sprite rows' site holds other bytes): the row is in, and the step runs as without it.
      write_ini(true, true);
      const auto [plugin, result] = init_case(L"sqrt_group_out", ROWS_SITE.address);
      *at(ROWS_SITE.address) ^= 1;
      Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && Logged("game code: sqrt sites ")
                 && sqrt_sites_with(true) == SQRT_SITE_COUNT,
             "sqrt: with one group of the row out the step runs: every site written");
    }
  }

  // An input of each form's fast path (atan2 y, x; sincos x; atan_i16 y, the int16 in its slot's dword; sin x), one of an
  // input class the kernel leaves to the game's instructions (a NaN; more than 128), and the fast path's with
  // atan_i16's int16 not 1, which is the game's instructions too.
  // atan2_lrint has atan2's inputs, ways and words in these cases' tables.
  const auto as_atan2 = [](uint8_t form) { return (form == FORM_ATAN2_LRINT) ? uint8_t{FORM_ATAN2} : form; };
  using MathsInputs = std::array<std::array<uint32_t, 2>, FORM_COUNT>;
  constexpr MathsInputs MATHS_FAST = {{{0x3f800000, 0xc0000000}, {0x3f800000, 0}, {0x3f800000, 1}, {0x3f800000, 0}}};
  constexpr MathsInputs MATHS_CLASS = {{{0x7fc00000, 0x3f800000}, {0x43480000, 0}, {0x7fc00000, 1}, {0x43480000, 0}}};
  constexpr MathsInputs MATHS_OTHER_INT = {
      {MATHS_FAST[FORM_ATAN2], MATHS_FAST[FORM_SINCOS], {0x3f800000, 2}, MATHS_FAST[FORM_SIN]}};
  constexpr uint32_t MXCSR_ROUND_DOWN = 0x3f80;
  // nop dword ptr [rax + 0x0]: the 4-byte nop behind a call-only site's call (sites.h CALL_PADS has it by length).
  constexpr std::array<uint8_t, 4> NOP_4 = {0x0f, 0x1f, 0x40, 0x00};
  // nop word ptr [rax + rax + 0x0] with a second 66 prefix: the 10-byte nop.
  constexpr std::array<uint8_t, 10> NOP_10 = {0x66, 0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00};
  const MathsMutant* mutant = nullptr;
  const MultiplyMutant* multiply_mutant = nullptr;
  const CellMutant* cell_mutant = nullptr;
  // One of sprite_mutants.h is the sprite rows' runs' own, far below: every case up to them runs as without it.
  const SpriteMutant* sprite_mutant = nullptr;
  if (argc > 4 && std::wcscmp(argv[3], L"-mutant") == 0) {
    const std::wstring_view name = argv[4];
    const auto known = std::ranges::find_if(MATHS_MUTANTS, [name](const MathsMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    const auto known_sort = std::ranges::find_if(SORT_MUTANTS, [name](const MathsMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    const auto known_pb_ent = std::ranges::find_if(PB_ENT_MUTANTS, [name](const MathsMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    const auto known_pb = std::ranges::find_if(PB_MUTANTS, [name](const MathsMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    const auto known_copy = std::ranges::find_if(STLF_KERNEL_MUTANTS, [name](const MathsMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    const auto known_entry = std::ranges::find_if(SORT_ENTRY_MUTANTS, [name](const MathsMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    const auto known_cell = std::ranges::find_if(CELL_MUTANTS, [name](const CellMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    const auto known_sprite = std::ranges::find_if(SPRITE_MUTANTS, [name](const SpriteMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    const auto known_lrint = std::ranges::find_if(LRINT_MUTANTS, [name](const MathsMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    const auto known_multiply = std::ranges::find_if(MULTIPLY_MUTANTS, [name](const MultiplyMutant& candidate) {
      return std::ranges::equal(name, std::string_view(candidate.name));
    });
    if (known != MATHS_MUTANTS.end()) {
      mutant = &*known;
    } else if (known_lrint != LRINT_MUTANTS.end()) {
      mutant = &*known_lrint;
    } else if (known_sort != SORT_MUTANTS.end()) {
      mutant = &*known_sort;
    } else if (known_pb_ent != PB_ENT_MUTANTS.end()) {
      mutant = &*known_pb_ent;
    } else if (known_pb != PB_MUTANTS.end()) {
      mutant = &*known_pb;
    } else if (known_copy != STLF_KERNEL_MUTANTS.end()) {
      mutant = &*known_copy;
    } else if (known_entry != SORT_ENTRY_MUTANTS.end()) {
      mutant = &*known_entry;
    } else if (known_cell != CELL_MUTANTS.end()) {
      cell_mutant = &*known_cell;
    } else if (known_sprite != SPRITE_MUTANTS.end()) {
      sprite_mutant = &*known_sprite;
    } else if (known_multiply != MULTIPLY_MUTANTS.end()) {
      multiply_mutant = &*known_multiply;
    } else {
      std::printf("FAIL: no mutant of that name in maths_mutants.h (LRINT_MUTANTS too), SORT_MUTANTS, PB_ENT_MUTANTS, "
                  "PB_MUTANTS, STLF_KERNEL_MUTANTS, SORT_ENTRY_MUTANTS, MULTIPLY_MUTANTS, CELL_MUTANTS or "
                  "sprite_mutants.h\n");
      return 1;
    }
  }
  {
    write_ini(true, true);
    const uintptr_t memory = next_code();
    const auto [plugin, result] = init_case(L"maths_default", 0);
    const auto [slots, kernels] = maths_placed();
    const auto [lrint_kernel, lrint_slot] = lrint_placed();
    const bool placed = result == 0 && kernels != 0 && slots == slots_at(memory);
    Expect(placed, "maths: the init's line names the block and its slots, at the next 8 bytes behind the stubs");
    // No silent fallback: in the default start atan2_lrint has its slot, right behind the other forms' in the first
    // request's grant, and its sites are its own.
    const size_t lrint_sites = static_cast<size_t>(std::ranges::count(CALL_SITES, FORM_ATAN2_LRINT, &CallSite::form));
    Expect(placed && lrint_sites == 10 && lrint_kernel == kernels + game_code::LRINT_BASE
               && lrint_slot == slots + (game_code::SLOT_FORM_COUNT * sizeof(uintptr_t)) && !Logged("atan2_lrint off")
               && lrint_sites_hold(true, [lrint_slot = lrint_slot](const Site&) { return lrint_slot; }),
           "maths: in the default start atan2_lrint has its slot behind the others and its ten sites call through it "
           "and jump over the game's int tail; no line says it is off");
    bool sites_right = placed;
    if (placed) {
      for (const CallSite& call : CALL_SITES) {
        const Site& site = SITES[call.label];
        std::array<uint8_t, CALL_SITE_LONGEST> written = {0xff, 0x15, 0, 0, 0, 0, 0xeb};
        // The slot the site calls through: its form's place in the slots (game_code.hpp FORM_SLOT); an atan2_lrint
        // site its form's own slot, or with none atan2's.
        const uintptr_t slot = ((call.form == FORM_ATAN2_LRINT && lrint_slot != 0)
                                    ? lrint_slot
                                    : (slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[as_atan2(call.form)])));
        const auto displacement =
            static_cast<int32_t>(slot - (uintptr_t{site.address} + game_code::CALL_SITE_SLOT_END));
        std::memcpy(written.data() + 2, &displacement, sizeof(displacement));
        written[7] = static_cast<uint8_t>(call.window_end - (site.address + game_code::CALL_SITE_FIXED_BYTES));
        std::memcpy(written.data() + game_code::CALL_SITE_FIXED_BYTES, call.words.data(),
                    sizeof(int16_t) * call.word_count);
        // The entry copy's site: the call and the 4-byte nop its kernel returns onto.
        if (call.form == FORM_PB_ENT) {
          std::ranges::copy(NOP_4, written.begin() + game_code::CALL_SITE_SLOT_END);
        }
        // The 16-byte copy's site: the call and the 1-byte nop.
        if (call.form == FORM_STLF_34F37F6) {
          written[game_code::CALL_SITE_SLOT_END] = 0x90;
        }
        // The line-of-sight multiplies' sites: the call and the 4-byte nop, or the 10-byte nop.
        if (call.form == FORM_STLF_DCD0EB) {
          std::ranges::copy(NOP_4, written.begin() + game_code::CALL_SITE_SLOT_END);
        }
        if (call.form == FORM_STLF_DCD785 || call.form == FORM_STLF_DCD83E) {
          std::ranges::copy(NOP_10, written.begin() + game_code::CALL_SITE_SLOT_END);
        }
        // A list append entry: a jmp through the slot.
        if (FORM_JUMP_ENTRY[call.form]) {
          written[1] = 0x25;
        }
        uintptr_t entry = 0;
        std::memcpy(&entry, at(slot), sizeof(entry));
        sites_right = sites_right && std::memcmp(at(site.address), written.data(), site.length) == 0
                      && *at(site.address + site.length) == site.window[SITE_MARGIN + site.length]
                      && entry == kernels + game_code::MATHS_ENTRIES[call.form]
                      && logged_line(site_line(site, "applied"));
      }
      Expect(sites_right, "maths: each site is the call through its form's slot, the jmp short to its window's end and "
                          "its slot words (a call-only form's: the call alone, or with its nop; a jump entry "
                          "form's: the jmp alone), the byte behind it the game's; the slot holds the form's kernel");
    }
    // A site that calls through another place, or a slot without its kernel, is not run: those bytes are not ours.
    if (sites_right) {
      maths_ready(kernels);
      // The whole block as game_code.hpp builds it for atan2_lrint (each kernel at its entry, the atan2 core's two
      // edits), which holds every kernel's own array at its entry.
      const auto& block = game_code::KERNEL_BLOCK_LRINT;
      const auto kernel_at = [&block](size_t entry, std::span<const uint8_t> kernel) {
        return std::equal(kernel.begin(), kernel.end(), block.begin() + entry);
      };
      MEMORY_BASIC_INFORMATION pages = {};
      Expect(VirtualQuery(at(kernels), &pages, sizeof(pages)) != 0 && pages.Protect == PAGE_EXECUTE_READ
                 && pages.Type == MEM_PRIVATE && block_is(kernels, block)
                 && reinterpret_cast<uintptr_t>(maths_latches) % alignof(game_code::MathsLatches) == 0
                 && kernel_at(game_code::SORT_RESULT_ENTRY, game_code::SORT_RESULT_KERNEL)
                 && game_code::SORT_RESULT_ENTRY % 16 == 0
                 && kernel_at(game_code::PB_ENT_ENTRY, game_code::PB_ENT_KERNEL)
                 && game_code::PB_ENT_ENTRY % game_code::BLOCK_ALIGNMENT == 0
                 && kernel_at(game_code::STLF_34F37F6_ENTRY, game_code::STLF_34F37F6_KERNEL)
                 && game_code::STLF_34F37F6_ENTRY % game_code::BLOCK_ALIGNMENT == 0
                 && kernel_at(game_code::SORT_ENTRY_ENTRY, game_code::SORT_ENTRY_KERNEL)
                 && game_code::SORT_ENTRY_ENTRY % game_code::BLOCK_ALIGNMENT == 0
                 && kernel_at(game_code::LRINT_BASE, game_code::LRINT_KERNEL)
                 && game_code::LRINT_BASE % game_code::BLOCK_ALIGNMENT == 0
                 && kernel_at(game_code::PB_U16_ENTRY, game_code::PB_U16_KERNEL)
                 && game_code::PB_U16_ENTRY % game_code::BLOCK_ALIGNMENT == 0
                 && kernel_at(game_code::PB_PTR_ENTRY, game_code::PB_PTR_KERNEL)
                 && game_code::PB_PTR_ENTRY % game_code::BLOCK_ALIGNMENT == 0
                 && kernel_at(game_code::STLF_DCD0EB_ENTRY, game_code::STLF_DCD0EB_KERNEL)
                 && kernel_at(game_code::STLF_DCD785_ENTRY, game_code::STLF_DCD785_KERNEL)
                 && kernel_at(game_code::STLF_DCD83E_ENTRY, game_code::STLF_DCD83E_KERNEL)
                 && game_code::STLF_DCD0EB_ENTRY % 16 == 0 && game_code::STLF_DCD785_ENTRY % 16 == 0
                 && game_code::STLF_DCD83E_ENTRY % 16 == 0
                 && maths_latches->fp_state_seen == 0
                 && std::ranges::all_of(maths_latches->used, [](const std::atomic<uint8_t>& used) { return used == 0; }),
             "maths: the block is the kernels' bytes with the latches' address and, for atan2_lrint, the atan2 core's "
             "two edits, in memory of the plugin's own that cannot be written; no latch is set");
      if (mutant != nullptr) {
        Expect(std::memcmp(at(kernels + mutant->offset), mutant->original.data(), mutant->size) == 0,
               "mutant: the block holds the bytes the mutant replaces");
        DWORD protection = 0;
        VirtualProtect(at(kernels), block.size(), PAGE_EXECUTE_READWRITE, &protection);
        std::memcpy(at(kernels + mutant->offset), mutant->bytes.data(), mutant->size);
        VirtualProtect(at(kernels), block.size(), protection, &protection);
        FlushInstructionCache(GetCurrentProcess(), at(kernels), block.size());
        std::printf("  mutant %s is in\n", mutant->name);
      }
      if (multiply_mutant != nullptr) {
        uint8_t* const kernel = at(kernels + game_code::MATHS_ENTRIES[multiply_mutant->form]);
        DWORD protection = 0;
        VirtualProtect(kernel, multiply_mutant->size, PAGE_EXECUTE_READWRITE, &protection);
        std::memcpy(kernel, multiply_mutant->bytes.data(), multiply_mutant->size);
        VirtualProtect(kernel, multiply_mutant->size, protection, &protection);
        FlushInstructionCache(GetCurrentProcess(), kernel, multiply_mutant->size);
        std::printf("  mutant %s is in\n", multiply_mutant->name);
      }

      // The Ziv leaf, called as the kernels call it (xmm0 = |A|, xmm1 = 0: E = 2^-45 |A|), on made-up A around both
      // midpoints of a float F: the float itself; just past a midpoint by more than E on either side (it passes, with
      // the float on that side); by less than E (it fails). The step is E / 64: E / 256 is half of the double's last
      // place at 1.0. Below the smallest normal float the leaf refuses (its lower neighbour is a denormal, which no
      // kernel makes). The leaf may write rax, rcx, rdx, xmm0-4, the flags and MXCSR's flags only.
      for (const uint32_t float_bits : {0x3f800000U, 0x3f7fffffU, 0x3f800001U, 0x00800000U, 0x40490fdbU}) {
        float value = 0.f;
        std::memcpy(&value, &float_bits, sizeof(value));
        const auto as_double = static_cast<double>(value);
        uint64_t double_bits = 0;
        std::memcpy(&double_bits, &as_double, sizeof(double_bits));
        struct ZivRow {
          double a = 0.;
          bool passes = false;
          uint32_t bits = 0;
        };
        std::vector<ZivRow> rows = {{.a = as_double, .passes = true, .bits = float_bits}};
        for (const bool upper : {false, true}) {
          const uint64_t midpoint_bits =
              upper ? (double_bits + 0x10000000) : (double_bits - ((float_bits == 0x00800000U) ? 0x20000000 : 0x10000000));
          double midpoint = 0.;
          std::memcpy(&midpoint, &midpoint_bits, sizeof(midpoint));
          const double e = midpoint * 0x1p-45;
          const uint32_t above = float_bits + (upper ? 1 : 0);
          rows.push_back({.a = midpoint + (e * (1. + 0x1p-6)), .passes = true, .bits = above});
          rows.push_back({.a = midpoint + (e * (1. - 0x1p-6)), .passes = false});
          rows.push_back({.a = midpoint - (e * (1. - 0x1p-6)), .passes = false});
          rows.push_back({.a = midpoint - (e * (1. + 0x1p-6)), .passes = above - 1 >= 0x00800000U, .bits = above - 1});
        }
        bool rows_right = true;
        for (const ZivRow& row : rows) {
          CpuState in = random_state();
          in.gpr[RSP] = arena_at(ARENA_RSP);
          std::memcpy(arena.bytes.data() + ARENA_RSP, &capture, sizeof(capture));
          in.xmm[0] = {};
          in.xmm[1] = {};
          std::memcpy(in.xmm[0].data(), &row.a, sizeof(row.a));
          CpuState out;
          run(kernels + game_code::ZIV_LEAF, in, &out);
          const bool passed = (out.flags & 0x40) != 0;
          const bool row_right = passed == row.passes && (!passed || static_cast<uint32_t>(out.gpr[RAX]) == row.bits);
          if (!row_right) {
            std::printf("    F 0x%08x, A %a: %s, eax 0x%08x (expected: %s, 0x%08x)\n", float_bits, row.a,
                        (passed ? "passes" : "fails"), static_cast<uint32_t>(out.gpr[RAX]),
                        (row.passes ? "passes" : "fails"), row.bits);
          }
          // What the leaf may write, taken out of the compare.
          for (const uint8_t number : {uint8_t{0}, uint8_t{1}, uint8_t{2}}) {
            out.gpr[number] = in.gpr[number];
          }
          std::copy_n(in.xmm.begin(), 5, out.xmm.begin());
          out.mxcsr &= ~uint32_t{0x3f};
          out.gpr[RSP] -= sizeof(capture);
          if (const char* written = difference(in, out, 0); written != nullptr) {
            std::printf("    F 0x%08x, A %a: the leaf wrote %s\n", float_bits, row.a, written);
            rows_right = false;
          }
          rows_right = rows_right && row_right;
        }
        Expect(rows_right, "maths, the Ziv leaf: F itself and A past each midpoint by more than E pass with the "
                           "right float, A within E of a midpoint fails; nothing else is written");
      }

      // The state contract, at every site (each has its own slot words), by each way through its kernel: every
      // general register, xmm0-15, the flags (a pattern, then its complement), MXCSR, the x87 control word, top and
      // tags, and all memory but the return address and the kernel's frame below rsp, as the game's bytes leave them.
      struct ContractPath {
        const char* what = nullptr;
        const MathsInputs& inputs;
        uint32_t mxcsr = MXCSR_DEFAULT;
        std::array<char, FORM_COUNT> path = {};  // by form
      };
      for (const ContractPath& contract :
           {ContractPath{.what = "maths, state: the fast path leaves everything but the result as the game's bytes do",
                         .inputs = MATHS_FAST,
                         .path = {'f', 'f', 'f', 'f'}},
            ContractPath{.what = "maths, state: an input class left to the game's instructions does",
                         .inputs = MATHS_CLASS,
                         .path = {'c', 'c', 'c', 'c'}},
            ContractPath{.what = "maths, state: a call with SSE rounding down, left to the game's instructions, does",
                         .inputs = MATHS_FAST,
                         .mxcsr = MXCSR_ROUND_DOWN,
                         .path = {'g', 'g', 'g', 'g'}},
            ContractPath{.what = "maths, state: atan_i16 with its int16 not 1, left to the game's instructions, does",
                         .inputs = MATHS_OTHER_INT,
                         .path = {'f', 'f', 'c', 'f'}}}) {
        bool kept = true;
        for (size_t index = 0; index < CALL_SITES.size(); ++index) {
          // A call-only form's sites have one way and their own cases, below.
          if (FORM_CALL_ONLY[CALL_SITES[index].form]) continue;
          for (int iteration = 0; iteration < 32; ++iteration) {
            for (uint8_t& byte : arena.bytes) {
              byte = static_cast<uint8_t>(random());
            }
            CpuState in = random_state();
            constexpr uint64_t FLAGS_PATTERN = 0x845;
            in.flags = 0x202 | (((iteration & 1) != 0) ? (ARITHMETIC_FLAGS ^ FLAGS_PATTERN) : FLAGS_PATTERN);
            in.mxcsr = contract.mxcsr;
            const WindowRun window =
                window_run(index, contract.inputs[as_atan2(CALL_SITES[index].form)], in, CONTROL_WORD_DEFAULT);
            const char path = contract.path[as_atan2(CALL_SITES[index].form)];
            if (kept && (window.differs != nullptr || window.path != path)) {
              std::printf("    %s: way '%c' (expected '%c'), differs in %s\n",
                          LABEL_WORDS[CALL_SITES[index].label], window.path, path,
                          ((window.differs != nullptr) ? window.differs : "nothing"));
            }
            kept = kept && window.differs == nullptr && window.path == path;
          }
        }
        Expect(kept, contract.what);
      }

      const CpuState plain = random_state();
      const auto first_of = [](MathsForm form) {
        return static_cast<size_t>(std::ranges::find(CALL_SITES, form, &CallSite::form) - CALL_SITES.begin());
      };
      // The FP gate: the fast path with x87 and SSE rounding to nearest and every exception masked, whatever the
      // precision control, flush-to-zero, denormals-are-zero and the sticky flags say; any other state is the game's
      // instructions, and its two words are latched.
      struct GateState {
        uint16_t control_word = CONTROL_WORD_DEFAULT;
        uint32_t mxcsr = MXCSR_DEFAULT;
        char path = 'f';
      };
      bool gate_right = true;
      for (const GateState& state :
           {GateState{}, GateState{.control_word = 0x037f}, GateState{.control_word = 0x007f},
            GateState{.mxcsr = 0x1fb2}, GateState{.mxcsr = 0x9fb2}, GateState{.mxcsr = 0x1ff2},
            GateState{.mxcsr = 0x9ff2}, GateState{.mxcsr = 0xdff2, .path = 'g'},
            GateState{.mxcsr = 0x3f80, .path = 'g'}, GateState{.mxcsr = 0x7f80, .path = 'g'},
            GateState{.mxcsr = 0x1d80, .path = 'g'}, GateState{.control_word = 0x067f, .path = 'g'},
            GateState{.control_word = 0x0a7f, .path = 'g'}, GateState{.control_word = 0x0e7f, .path = 'g'},
            GateState{.control_word = 0x027b, .path = 'g'}}) {
        for (const MathsForm form : {FORM_ATAN2, FORM_SINCOS, FORM_ATAN_I16, FORM_SIN, FORM_ATAN2_LRINT}) {
          CpuState in = plain;
          in.mxcsr = state.mxcsr;
          const WindowRun window = window_run(first_of(form), MATHS_FAST[as_atan2(form)], in, state.control_word);
          const bool state_right = window.differs == nullptr && window.path == state.path
                                   && (state.path != 'g' || (maths_latches->fp_control_word == state.control_word
                                                             && maths_latches->mxcsr == state.mxcsr));
          if (!state_right) {
            std::printf("    %s cw 0x%04x mxcsr 0x%04x: way '%c', differs in %s\n", FORM_WORDS[form],
                        state.control_word, state.mxcsr, window.path,
                        ((window.differs != nullptr) ? window.differs : "nothing"));
          }
          gate_right = gate_right && state_right;
        }
      }
      x87_start(CONTROL_WORD_DEFAULT);
      Expect(gate_right, "maths, the FP gate: nearest and masked runs the fast path, any other state the game's "
                         "instructions with its words latched; the same floats and state either way");

      // The edge classes: every pair (atan2) and every one (sincos; sin; atan_i16 with its int16 1, 2, 0, -1 and a 1
      // under other bits of its slot's dword) of both zeros, the smallest and largest denormal and normal floats, the
      // neighbours of 1, 2^-30 and 128, both infinities and NaNs of both kinds; and atan2's zero table (a zero in
      // either place) on the fast path.
      constexpr std::array<uint32_t, 22> EDGES = {
          0x00000000, 0x00000001, 0x007fffff, 0x00800000, 0x00800001, 0x30ffffff, 0x31000000, 0x31000001,
          0x3f7fffff, 0x3f800000, 0x3f800001, 0x3f490fdb, 0x42ffffff, 0x43000000, 0x43000001, 0x7f7fffff,
          0x7f800000, 0x7f800001, 0x7fc00000, 0x7fffffff, 0x40490fdb, 0x01000000,
      };
      bool edges_right = true;
      bool zeros_fast = true;
      for (const uint32_t y : EDGES) {
        for (const uint32_t sign_y : {0U, 0x80000000U}) {
          const WindowRun one = window_run(first_of(FORM_SINCOS), {y | sign_y, 0}, plain, CONTROL_WORD_DEFAULT);
          if (edges_right && one.differs != nullptr) {
            std::printf("    sincos x 0x%08x: differs in %s\n", y | sign_y, one.differs);
          }
          edges_right = edges_right && one.differs == nullptr;
          const WindowRun sine = window_run(first_of(FORM_SIN), {y | sign_y, 0}, plain, CONTROL_WORD_DEFAULT);
          if (edges_right && sine.differs != nullptr) {
            std::printf("    sin x 0x%08x: differs in %s\n", y | sign_y, sine.differs);
          }
          edges_right = edges_right && sine.differs == nullptr;
          for (const uint32_t number : {1U, 2U, 0U, 0xffffU, 0x10001U}) {
            const WindowRun counted =
                window_run(first_of(FORM_ATAN_I16), {y | sign_y, number}, plain, CONTROL_WORD_DEFAULT);
            if (edges_right && counted.differs != nullptr) {
              std::printf("    atan_i16 y 0x%08x int16 0x%x: differs in %s\n", y | sign_y, number, counted.differs);
            }
            edges_right = edges_right && counted.differs == nullptr
                          && (counted.path == 'c' || static_cast<uint16_t>(number) == 1);
          }
          for (const uint32_t x : EDGES) {
            for (const uint32_t sign_x : {0U, 0x80000000U}) {
              for (const MathsForm form : {FORM_ATAN2, FORM_ATAN2_LRINT}) {
                const WindowRun pair = window_run(first_of(form), {y | sign_y, x | sign_x}, plain, CONTROL_WORD_DEFAULT);
                if (edges_right && pair.differs != nullptr) {
                  std::printf("    %s y 0x%08x x 0x%08x: differs in %s\n", FORM_WORDS[form], y | sign_y, x | sign_x,
                              pair.differs);
                }
                edges_right = edges_right && pair.differs == nullptr;
                // A zero against a zero or a normal number.
                if ((y == 0 && (x == 0 || (x >= 0x00800000 && x < 0x7f800000)))
                    || (x == 0 && y >= 0x00800000 && y < 0x7f800000)) {
                  zeros_fast = zeros_fast && pair.path == 'f';
                }
              }
            }
          }
        }
      }
      Expect(edges_right, "maths: every edge class gives the game's floats, ints and state, alone and in pairs");
      Expect(zeros_fast, "maths: atan2's zero table is on the fast path, for atan2_lrint too");
      {
        // The fast store's own latch: one fast call through an atan2_lrint site sets its form's byte and not atan2's
        // (window_run cleared them before the call).
        const WindowRun window =
            window_run(first_of(FORM_ATAN2_LRINT), MATHS_FAST[FORM_ATAN2], plain, CONTROL_WORD_DEFAULT);
        Expect(window.differs == nullptr && maths_latches->used[FORM_ATAN2_LRINT] == 1
                   && maths_latches->used[FORM_ATAN2] == 0,
               "maths: a fast call of an atan2_lrint site sets that form's latch, not atan2's");
      }

      // The sort result sites (the call-only form): the generated rows are the design's; each written site differs from
      // the game's in its first 6 bytes only, and its held range still holds; and from one state and memory the site
      // (the call, the kernel, then the game's two instructions behind it) leaves what the game's own three
      // instructions leave: every general register, the flags, MXCSR, xmm0-15 and all memory. Apart: the 8 bytes
      // below rsp, where ours leaves its return address, the instruction behind the site.
      {
        struct SortRow {
          SiteLabel label = LABEL_COUNT;
          uint32_t address = 0;
          uint32_t held_end = 0;
          uint64_t span_hash = 0;
          uint64_t whole_hash = 0;
        };
        constexpr std::array<uint8_t, 6> SORT_LOAD = {0xf3, 0x0f, 0x7e, 0x54, 0x24, 0x28};  // movq xmm2, [rsp + 0x28]
        std::array<CpuState, 256> states;
        for (CpuState& state : states) {
          state = random_state();
          state.gpr[RSP] = arena_at(ARENA_RSP);
          // The entity the game's two instructions behind the site read (r13 at the first site, r12 at the second).
          state.gpr[R13] = arena_at(ARENA_R13);
          state.gpr[R12] = arena_at(ARENA_R13);
        }
        for (uint8_t& byte : arena.bytes) {
          byte = static_cast<uint8_t>(random());
        }
        for (const SortRow& row : {SortRow{.label = LABEL_SORT_RESULT_75A3AB,
                                           .address = 0x75a3ab,
                                           .held_end = 0x75a3c0,
                                           .span_hash = 0x060422836caabf73,
                                           .whole_hash = 0xdb6528816d8d0fdf},
                                   SortRow{.label = LABEL_SORT_RESULT_75A49E,
                                           .address = 0x75a49e,
                                           .held_end = 0x75a4b5,
                                           .span_hash = 0x8879f65a149b8741,
                                           .whole_hash = 0x1aa3624556be8c9d}}) {
          const Site& site = SITES[row.label];
          const auto call = std::ranges::find(CALL_SITES, row.label, &CallSite::label);
          const auto index = static_cast<size_t>(call - CALL_SITES.begin());
          const HeldRange& range = *std::ranges::find(HELD_RANGES, row.label, &HeldRange::label);
          const uint8_t* game = maths_references + (index * MATHS_REFERENCE_BYTES);
          Expect(site.address == row.address && site.length == SORT_LOAD.size() && site.kind == SITE_CALL
                     && site.row == ROW_GAME_CODE
                     && std::equal(SORT_LOAD.begin(), SORT_LOAD.end(), site.window.data() + SITE_MARGIN)
                     && call->form == FORM_SORT_RESULT && call->word_count == 0 && call->window_end == row.held_end
                     && range.lo == row.address && range.hi == row.held_end && range.span_hash == row.span_hash
                     && range.whole_hash == row.whole_hash,
                 "sort result: the row, its call-only form and its held range are the design's");
          Expect(std::memcmp(at(site.address), game, site.length) != 0
                     && std::memcmp(at(site.address + site.length), game + site.length,
                                    row.held_end - (site.address + site.length))
                            == 0
                     && HeldRangeUnchanged(range, true),
                 "sort result: the written site is the call alone, the rest of its held range the game's");
          // One result (the two floats at the site's slot) from one state in one MXCSR state, on the game's bytes and
          // on the written site.
          const auto differs = [&](uint64_t result, CpuState in, uint32_t mxcsr) -> const char* {
            in.mxcsr = mxcsr;
            std::memcpy(arena.bytes.data() + ARENA_RSP + SORT_RESULT_SLOT, &result, sizeof(result));
            const Arena before = arena;
            const auto memory_kept = [&] {
              return std::equal(arena.bytes.begin(), arena.bytes.begin() + (ARENA_RSP - 8), before.bytes.begin())
                     && std::equal(arena.bytes.begin() + ARENA_RSP, arena.bytes.end(), before.bytes.begin() + ARENA_RSP);
            };
            CpuState game_out;
            run(reinterpret_cast<uintptr_t>(game), in, &game_out);
            if (!memory_kept()) return "the memory (the game's bytes)";
            CpuState out;
            run(site.address, in, &out);
            if (const char* state = difference(game_out, out, ~uint64_t{0}); state != nullptr) return state;
            if (!memory_kept()) return "the memory";
            uint64_t return_address = 0;
            std::memcpy(&return_address, arena.bytes.data() + ARENA_RSP - 8, sizeof(return_address));
            if (return_address != site.address + site.length) return "the return address below rsp";
            return nullptr;
          };
          const char* sort_differs = nullptr;
          for (uint32_t count = 0; count < (uint32_t{1} << 20) && sort_differs == nullptr; ++count) {
            const uint64_t result = random();
            for (const uint32_t mxcsr : mxcsr_states) {
              if (sort_differs != nullptr) break;
              sort_differs = differs(result, states[count & 0xff], mxcsr);
            }
          }
          for (const uint32_t low : FLOAT_EDGES) {
            for (const uint32_t high : FLOAT_EDGES) {
              for (const uint32_t mxcsr : mxcsr_states) {
                if (sort_differs != nullptr) break;
                sort_differs = differs((uint64_t{high} << 32) | low, states[(low ^ high) & 0xff], mxcsr);
              }
            }
          }
          if (sort_differs != nullptr) {
            std::printf("    %s differs: %s\n", LABEL_WORDS[row.label], sort_differs);
          }
          Expect(sort_differs == nullptr,
                 "sort result: 2^20 random results and every pair of the floats' edge classes, each in 17 MXCSR "
                 "states, leave the game's registers, flags and memory");
        }
        char kernel_line[96];
        std::snprintf(kernel_line, sizeof(kernel_line), "renodx_attila64: game code: sort result kernel %#zx (16 bytes)",
                      kernels + game_code::SORT_RESULT_ENTRY);
        Expect(logged_line(kernel_line), "sort result: the init's line names the kernel's 16 bytes");
      }

      // The entry copy site (the call-only form pb_ent with a 4-byte nop): the generated row is the design's; the
      // written site differs from the game's in exactly its 10 bytes, the call through its form's slot and the nop;
      // and the game's append function (0x746420) with room in the list (the paths that call the allocator are not
      // run: the site's bytes are the same instructions on each), entered as its caller enters it and left by its
      // ret, leaves with the site written what it leaves with the game's bytes: every general register, the flags,
      // MXCSR, xmm0-15 and all memory. Apart: the 8 bytes below the function's frame (its entry rsp - 48), where
      // ours leaves its return address (the nop's), and only when the site runs.
      {
        const Site& site = SITES[LABEL_PB_COPY_7465FE];
        const auto call = std::ranges::find(CALL_SITES, LABEL_PB_COPY_7465FE, &CallSite::label);
        const HeldRange& range = *std::ranges::find(HELD_RANGES, LABEL_PB_COPY_7465FE, &HeldRange::label);
        // movups xmm0, [r14 + 0x10]; movups xmm1, [r14 + 0x20]
        constexpr std::array<uint8_t, 10> ENTRY_LOADS = {0x41, 0x0f, 0x10, 0x46, 0x10, 0x41, 0x0f, 0x10, 0x4e, 0x20};
        constexpr uintptr_t APPEND = 0x746420;
        constexpr size_t ENTRY_BYTES = 0x38;
        // The function's five pushes, and the call's return address below them.
        constexpr size_t FRAME_BYTES = 40;
        // The function runs to its ret here: the game's bytes behind the site again, where the windows' runs end
        // in a jump (maths_ready), which the block's end puts back.
        const auto end_window = [&](bool jump) {
          if (jump) {
            jump_to_exit(at(call->window_end));
          } else {
            std::memcpy(at(call->window_end), site.window.data() + SITE_MARGIN + site.length, 5);
          }
          FlushInstructionCache(GetCurrentProcess(), at(call->window_end), 5);
        };
        end_window(false);
        Expect(site.address == 0x7465fe && site.length == ENTRY_LOADS.size() && site.kind == SITE_CALL
                   && site.row == ROW_GAME_CODE
                   && std::equal(ENTRY_LOADS.begin(), ENTRY_LOADS.end(), site.window.data() + SITE_MARGIN)
                   && call->form == FORM_PB_ENT && call->word_count == 0 && call->window_end == 0x746608
                   && range.lo == 0x7465fe && range.hi == 0x746608 && range.span_hash == 0xcbf29ce484222325
                   && range.whole_hash == 0x0fdfdf339be1c1ad,
               "entry copy: the row, its call-only form and its held range are the design's");
        std::array<uint8_t, ENTRY_LOADS.size()> ours = {};
        std::memcpy(ours.data(), at(site.address), ours.size());
        int32_t displacement = 0;
        std::memcpy(&displacement, ours.data() + 2, sizeof(displacement));
        // A site that holds other bytes is not run below (they may store anywhere).
        const bool site_written =
            ours[0] == 0xff && ours[1] == 0x15
            && site.address + game_code::CALL_SITE_SLOT_END + displacement
                   == slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[FORM_PB_ENT])
            && std::equal(NOP_4.begin(), NOP_4.end(), ours.begin() + game_code::CALL_SITE_SLOT_END)
            && std::memcmp(at(site.address - SITE_MARGIN), site.window.data(), SITE_MARGIN) == 0
            && std::memcmp(at(site.address + site.length), site.window.data() + SITE_MARGIN + site.length, SITE_MARGIN)
                   == 0;
        Expect(site_written,
               "entry copy: the written site is the call through its slot and the 4-byte nop, the bytes around it "
               "the game's");
        // The game's bytes for the runs: a copy of the function with the game's 10 bytes at the site (with room it
        // calls nothing and jumps only inside itself, so the copy runs as the function does).
        constexpr size_t APPEND_BYTES = 0x202;
        auto* game_append = static_cast<uint8_t*>(api.code_near_game(APPEND_BYTES));
        std::memcpy(game_append, at(APPEND), APPEND_BYTES);
        std::memcpy(game_append + (site.address - APPEND), site.window.data() + SITE_MARGIN, site.length);
        FlushInstructionCache(GetCurrentProcess(), game_append, APPEND_BYTES);
        // One append on each byte set from the same state and memory: rdi = the list {capacity, size, data} in the
        // arena, rsi = the entry, the return address the thunk's pad. What ours left other than the game's (nullptr:
        // nothing), or a wrong answer: the size one more, and where the call copies (`copies`) the entry's bytes in
        // its element. Below the frame, where a run of the site leaves its return address, both runs start from a
        // sentinel: ours leaves the nop's address there when the list has storage, the sentinel when it has none (the
        // site is not run); the game's leaves the sentinel.
        constexpr uint64_t RETURN_SENTINEL = 0x5a5aa5a5c3c33c3c;
        constexpr size_t RETURN_SLOT = ARENA_RSP - FRAME_BYTES - sizeof(uint64_t);
        struct EntryCall {
          uint32_t capacity = 0;
          uint32_t size = 0;
          uint64_t data = 0;
          uintptr_t entry_address = 0;
          bool copies = false;
        };
        CpuState in = random_state();
        const auto entry_differs = [&](const EntryCall& append) -> const char* {
          if (!site_written) return "the written site (not run)";
          in.gpr[RSP] = arena_at(ARENA_RSP);
          in.gpr[RDI] = arena_at(ARENA_INPUT);
          in.gpr[RSI] = append.entry_address;
          std::memcpy(arena.bytes.data() + ARENA_RSP, &exit_pad, sizeof(exit_pad));
          std::memcpy(arena.bytes.data() + RETURN_SLOT, &RETURN_SENTINEL, sizeof(RETURN_SENTINEL));
          std::memcpy(arena.bytes.data() + ARENA_INPUT, &append.capacity, sizeof(append.capacity));
          std::memcpy(arena.bytes.data() + ARENA_INPUT + 4, &append.size, sizeof(append.size));
          std::memcpy(arena.bytes.data() + ARENA_INPUT + 8, &append.data, sizeof(append.data));
          std::array<uint8_t, ENTRY_BYTES> entry = {};
          std::memcpy(entry.data(), at(append.entry_address), entry.size());
          const Arena before = arena;
          CpuState game_out;
          run(reinterpret_cast<uintptr_t>(game_append), in, &game_out);
          Arena game_arena = arena;
          arena = before;
          CpuState out;
          run(APPEND, in, &out);
          if (const char* differs = difference(game_out, out, ~uint64_t{0}); differs != nullptr) return differs;
          uint64_t return_address = 0;
          std::memcpy(&return_address, arena.bytes.data() + RETURN_SLOT, sizeof(return_address));
          if (return_address != ((append.data + (ENTRY_BYTES * uint64_t{append.size}) != 0)
                                     ? (site.address + game_code::CALL_SITE_SLOT_END)
                                     : RETURN_SENTINEL)) {
            return "the return address below the frame";
          }
          if (std::memcmp(game_arena.bytes.data() + RETURN_SLOT, &RETURN_SENTINEL, sizeof(RETURN_SENTINEL)) != 0) {
            return "the game's bytes write below the frame";
          }
          std::memcpy(game_arena.bytes.data() + RETURN_SLOT, &return_address, sizeof(return_address));
          if (arena != game_arena) return "the memory";
          uint32_t size = 0;
          std::memcpy(&size, arena.bytes.data() + ARENA_INPUT + 4, sizeof(size));
          if (size != append.size + 1) return "the size";
          if (append.copies
              && std::memcmp(at(append.data + (ENTRY_BYTES * uint64_t{append.size})), entry.data(), entry.size())
                     != 0) {
            return "the element";
          }
          return nullptr;
        };
        const auto entry_expect = [](const char* differs, const char* what) {
          if (differs != nullptr) {
            std::printf("    entry copy differs: %s\n", differs);
          }
          Expect(differs == nullptr, what);
        };
        // 2^20 appends with room: random entries at each of 16 alignments, written as the caller writes them (a
        // qword, two dwords, a word, two bytes never written, a dword, four qwords); random lists; a new state every
        // 4096.
        const char* fast_differs = nullptr;
        for (uint32_t count = 0; count < (uint32_t{1} << 20) && fast_differs == nullptr; ++count) {
          if ((count & 0xfff) == 0) {
            in = random_state();
          }
          uint8_t* const entry = arena.bytes.data() + ARENA_R13 + (count & 15);
          const std::array<uint64_t, 7> fields = {random(), random(), random(), random(), random(), random(), random()};
          std::memcpy(entry, &fields[0], 8);
          std::memcpy(entry + 0x08, &fields[1], 4);
          std::memcpy(entry + 0x0c, reinterpret_cast<const uint8_t*>(&fields[1]) + 4, 4);
          std::memcpy(entry + 0x10, &fields[2], 2);
          std::memcpy(entry + 0x14, reinterpret_cast<const uint8_t*>(&fields[2]) + 4, 4);
          std::memcpy(entry + 0x18, &fields[3], 8);
          std::memcpy(entry + 0x20, &fields[4], 8);
          std::memcpy(entry + 0x28, &fields[5], 8);
          std::memcpy(entry + 0x30, &fields[6], 8);
          // A size with room above it, and a capacity above the size.
          const uint32_t size = std::min(static_cast<uint32_t>(random()), 0xfffffffeU);
          fast_differs = entry_differs(
              {.capacity = size + 1 + static_cast<uint32_t>(random() % (0xffffffffU - size)),
               .size = size,
               .data = arena_at(ARENA_ROW + ((count >> 4) & 7)) - (ENTRY_BYTES * uint64_t{size}),
               .entry_address = reinterpret_cast<uintptr_t>(entry),
               .copies = true});
        }
        entry_expect(fast_differs,
                     "entry copy: 2^20 appends with room leave the game's registers, flags and memory, at each "
                     "alignment of the entry");
        // The edges: the last free element; the largest list; an entry that overlaps its element at every distance
        // (the stores in front of the two loads, and the loads before their stores, in the game's order); no element
        // storage (the address wraps to 0: nothing is copied, the size counts).
        const char* edge_differs = entry_differs({.capacity = 8,
                                                  .size = 7,
                                                  .data = arena_at(ARENA_ROW) - (ENTRY_BYTES * 7),
                                                  .entry_address = arena_at(ARENA_R13),
                                                  .copies = true});
        if (edge_differs == nullptr) {
          edge_differs = entry_differs({.capacity = 0xffffffff,
                                        .size = 0xfffffffe,
                                        .data = arena_at(ARENA_ROW) - (ENTRY_BYTES * uint64_t{0xfffffffe}),
                                        .entry_address = arena_at(ARENA_R13),
                                        .copies = true});
        }
        for (ptrdiff_t distance = -static_cast<ptrdiff_t>(ENTRY_BYTES);
             distance <= static_cast<ptrdiff_t>(ENTRY_BYTES) && edge_differs == nullptr; ++distance) {
          edge_differs = entry_differs({.capacity = 4,
                                        .size = 3,
                                        .data = arena_at(ARENA_ROW) - (ENTRY_BYTES * 3),
                                        .entry_address = arena_at(ARENA_ROW) + distance});
        }
        for (const uint32_t size : {0U, 1U, 0x12345U}) {
          if (edge_differs != nullptr) break;
          edge_differs = entry_differs({.capacity = size + 1,
                                        .size = size,
                                        .data = uint64_t{0} - (ENTRY_BYTES * uint64_t{size}),
                                        .entry_address = arena_at(ARENA_R13)});
        }
        entry_expect(edge_differs,
                     "entry copy: the last free element, the largest list, an entry that overlaps its element and a "
                     "list without storage leave the game's registers, flags and memory");
        // The three append kernels' line: the 16-bit list's, the pointer list's, the entry copy's.
        char kernel_line[192];
        std::snprintf(kernel_line, sizeof(kernel_line),
                      "renodx_attila64: game code: push_back kernels %#zx %#zx %#zx (53, 51, 42 bytes; slots asked "
                      "119 B, granted 13 of 13 forms)",
                      kernels + game_code::PB_U16_ENTRY, kernels + game_code::PB_PTR_ENTRY,
                      kernels + game_code::PB_ENT_ENTRY);
        Expect(logged_line(kernel_line),
               "entry copy: the init's line names the three append kernels, their bytes and what the slots took");
        end_window(true);
      }

      // The two list append entries (the jump entry forms pb_u16 and pb_ptr). The generated rows are the design's and
      // each written site differs from the game's in exactly its six bytes, a jmp through its form's slot; the rest
      // of its function, its held range, is the game's. Then each function entered as its callers enter it and left
      // by its ret, with the site written and with the game's bytes:
      // with room in the list (the game's bytes run in a copy: with room the function calls nothing and jumps only
      // inside itself) ours leaves every general register, MXCSR, xmm0-15 and all memory as the game's do, the
      // pointer list's with the game's flags too (the 16-bit list's kernel leaves other flags, which no caller
      // reads: sites.h). Apart: the 40 bytes below the entry's rsp, where the game leaves its five pushes and ours
      // writes nothing;
      // a full list up to the jump back (the kernel's copy with its jump-back quadword aimed at the thunk, against
      // the game's three pushes): the same stack and registers but rcx and rdx, which hold the size and the capacity
      // the kernel read and the game's next instructions load again;
      // a full list through the kernel's own jump back and the game's grow code to its ret, in the image, with the
      // game's allocator and its free replaced by the stand-ins below for both runs: everything the same, flags too.
      {
        struct AppendForm {
          const char* name = nullptr;
          SiteLabel label = LABEL_COUNT;
          MathsForm form = FORM_ATAN2;
          size_t kernel = 0;  // in the block
          size_t kernel_bytes = 0;
          uint64_t back = 0;
          uint32_t end = 0;  // the function's
          uint64_t span_hash = 0;
          uint64_t whole_hash = 0;
          std::array<uint8_t, 6> pushes = {};
          // The list's fields from rdi, and an element's bytes.
          size_t capacity_at = 0;
          size_t size_at = 0;
          size_t data_at = 0;
          size_t element_bytes = 0;
          // rsi is the element's address (the 16-bit list) or the element itself (the pointer list).
          bool by_address = false;
          uint64_t flags_mask = 0;
          // The element's store in the function and in the kernel: where a list without storage faults (the pointer
          // list has no test for it; 0: the form has the test).
          uint32_t store = 0;
          size_t kernel_store = 0;
        };
        constexpr uintptr_t ALLOCATE = 0x525f10;
        constexpr uintptr_t RELEASE = 0x525fd0;
        constexpr size_t FRAME_BYTES = 40;
        // What the grow runs see besides the arena: the stand-ins' record, the list's old storage and the block the
        // allocator's stand-in hands out.
        struct GrowMemory {
          uint64_t allocations = 0;
          uint64_t allocated_bytes = 0;
          uint64_t allocated_heap = 0;
          uint64_t released = 0;
          uint64_t block = 0;
          std::array<uint8_t, 0x8000> old_storage = {};
          std::array<uint8_t, 0x10100> fresh = {};
          bool operator==(const GrowMemory&) const = default;
        };
        static_assert(offsetof(GrowMemory, allocated_bytes) == 0x08 && offsetof(GrowMemory, allocated_heap) == 0x10
                      && offsetof(GrowMemory, released) == 0x18 && offsetof(GrowMemory, block) == 0x20);
        const auto grow = std::make_unique<GrowMemory>();
        // movabs rax, grow; inc qword ptr [rax]; mov [rax + 0x8], rdi; mov [rax + 0x10], rsi; mov rax, [rax + 0x20]; ret
        std::array<uint8_t, 26> allocate_stand_in = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0x48, 0xff, 0x00, 0x48, 0x89, 0x78, 0x08,
                                                    0x48, 0x89, 0x70, 0x10, 0x48, 0x8b, 0x40, 0x20, 0xc3};
        // movabs rax, grow; mov [rax + 0x18], rdi; ret
        std::array<uint8_t, 15> release_stand_in = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0x48, 0x89, 0x78, 0x18, 0xc3};
        const auto grow_address = reinterpret_cast<uintptr_t>(grow.get());
        std::memcpy(allocate_stand_in.data() + 2, &grow_address, sizeof(grow_address));
        std::memcpy(release_stand_in.data() + 2, &grow_address, sizeof(grow_address));
        // These runs' memory is an arena of their own with room below it: a run that ends in an exception (the
        // pointer list without storage; a wrong kernel's jump) has Windows write the exception's records below the
        // run's rsp, further down than the shared arena reaches.
        struct DeepArena {
          std::array<uint8_t, 0x6000> below = {};
          Arena arena;
        };
        static DeepArena deep;
        Arena& memory = deep.arena;
        const auto memory_at = [&memory](size_t offset) {
          return reinterpret_cast<uintptr_t>(memory.bytes.data() + offset);
        };
        // One run with any exception in it caught (a wrong kernel may jump anywhere): whether one was.
        void* trap = AddVectoredExceptionHandler(1, TrapAnyException);
        const auto trapped_run = [&](uintptr_t target, const CpuState& in, CpuState* out) {
          trap_armed = true;
          run(target, in, out);
          const bool trapped = !trap_armed;
          trap_armed = false;
          return trapped;
        };
        for (const AppendForm& append :
             {AppendForm{.name = "list append (16-bit)",
                         .label = LABEL_PB_ENTRY_6B7F50,
                         .form = FORM_PB_U16,
                         .kernel = game_code::PB_U16_ENTRY,
                         .kernel_bytes = game_code::PB_U16_KERNEL.size(),
                         .back = PB_U16_BACK,
                         .end = 0x6b8072,
                         .span_hash = 0x831535c9fd19da7e,
                         .whole_hash = 0x90b774c9bf1883e0,
                         .pushes = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54},
                         .capacity_at = 0,
                         .size_at = 4,
                         .data_at = 8,
                         .element_bytes = 2,
                         .by_address = true},
              AppendForm{.name = "list append (pointer)",
                         .label = LABEL_PB_ENTRY_6877B0,
                         .form = FORM_PB_PTR,
                         .kernel = game_code::PB_PTR_ENTRY,
                         .kernel_bytes = game_code::PB_PTR_KERNEL.size(),
                         .back = PB_PTR_BACK,
                         .end = 0x687861,
                         .span_hash = 0xb78d96aee3f343e3,
                         .whole_hash = 0x7e4e3b1815cf5340,
                         .pushes = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55},
                         .capacity_at = 8,
                         .size_at = 0xc,
                         .data_at = 0x10,
                         .element_bytes = 8,
                         .flags_mask = ~uint64_t{0},
                         .store = 0x68784c,
                         .kernel_store = 0x14}}) {
          const Site& site = SITES[append.label];
          const auto call = std::ranges::find(CALL_SITES, append.label, &CallSite::label);
          const HeldRange& range = *std::ranges::find(HELD_RANGES, append.label, &HeldRange::label);
          const std::vector<uint8_t>& game_range = game_bytes[static_cast<size_t>(&range - HELD_RANGES.data())];
          const std::string name = append.name;
          const auto expect = [&name](bool ok, const char* what) { Expect(ok, (name + ": " + what).c_str()); };
          uint64_t source_back = 0;
          std::memcpy(&source_back,
                      game_code::KERNEL_BLOCK_PLAIN.data() + append.kernel + append.kernel_bytes - sizeof(source_back),
                      sizeof(source_back));
          expect(site.address + append.pushes.size() == append.back && site.length == append.pushes.size()
                     && site.kind == SITE_CALL && site.row == ROW_GAME_CODE
                     && std::equal(append.pushes.begin(), append.pushes.end(), site.window.data() + SITE_MARGIN)
                     && call != CALL_SITES.end() && call->form == append.form && call->word_count == 0
                     && call->plain_end == 0 && call->window_end == append.end && FORM_JUMP_ENTRY[append.form]
                     && FORM_CALL_ONLY[append.form] && range.lo == site.address && range.hi == append.end
                     && range.span_hash == append.span_hash && range.whole_hash == append.whole_hash
                     && source_back == append.back,
                 "the row, its jump entry form and its held range, the whole function, are the design's; the "
                 "kernel's last 8 bytes are the generated jump-back address");
          std::array<uint8_t, 6> ours = {};
          std::memcpy(ours.data(), at(site.address), ours.size());
          int32_t displacement = 0;
          std::memcpy(&displacement, ours.data() + 2, sizeof(displacement));
          // A site that holds other bytes is not run below (they may store anywhere).
          const bool site_written =
              ours[0] == 0xff && ours[1] == 0x25
              && site.address + game_code::CALL_SITE_SLOT_END + displacement
                     == slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[append.form])
              && std::memcmp(at(site.address - SITE_MARGIN), site.window.data(), SITE_MARGIN) == 0
              && std::memcmp(at(site.address + site.length), game_range.data() + SITE_MARGIN + site.length,
                             range.hi - range.lo - site.length)
                     == 0;
          expect(site_written, "the written site is the jmp through its slot, six bytes; the bytes in front of it "
                               "and the rest of its function are the game's");
          // The game's bytes for the runs with room: a copy of the function with the game's six bytes at its start.
          const size_t function_bytes = range.hi - range.lo;
          auto* game_function = static_cast<uint8_t*>(api.code_near_game(function_bytes));
          std::memcpy(game_function, game_range.data() + SITE_MARGIN, function_bytes);
          FlushInstructionCache(GetCurrentProcess(), game_function, function_bytes);
          // One append: the list at rdi in the arena, rsi, the return address the thunk's pad.
          struct ListCall {
            uint32_t capacity = 0;
            uint32_t size = 0;
            uint64_t data = 0;
            uint64_t rsi = 0;
          };
          CpuState in = random_state();
          const auto enter = [&](const ListCall& list) {
            in.gpr[RSP] = memory_at(ARENA_RSP);
            in.gpr[RDI] = memory_at(ARENA_INPUT);
            in.gpr[RSI] = list.rsi;
            std::memcpy(memory.bytes.data() + ARENA_RSP, &exit_pad, sizeof(exit_pad));
            // Behind the return address no address at all: a wrong kernel that returns through it stops there.
            std::memset(memory.bytes.data() + ARENA_RSP + sizeof(exit_pad), 0xa5, sizeof(exit_pad));
            std::memset(memory.bytes.data() + ARENA_RSP - FRAME_BYTES, 0xa5, FRAME_BYTES);
            std::memcpy(memory.bytes.data() + ARENA_INPUT + append.capacity_at, &list.capacity, sizeof(list.capacity));
            std::memcpy(memory.bytes.data() + ARENA_INPUT + append.size_at, &list.size, sizeof(list.size));
            std::memcpy(memory.bytes.data() + ARENA_INPUT + append.data_at, &list.data, sizeof(list.data));
          };
          // With room: what ours left other than the game's (nullptr: nothing). `faults`: a list without storage
          // whose form does not test for it, where both runs must stop at the element's store with nothing stored.
          const auto fast_differs = [&](const ListCall& list, bool faults) -> const char* {
            if (!site_written) return "the written site (not run)";
            enter(list);
            const Arena before = memory;
            CpuState game_out;
            const bool game_trapped = trapped_run(reinterpret_cast<uintptr_t>(game_function), in, &game_out);
            const uintptr_t game_trap = trap_address;
            Arena game_arena = memory;
            memory = before;
            CpuState out;
            const bool trapped = trapped_run(site.address, in, &out);
            if (game_trapped != faults) return "the game's bytes: an exception, or none where one is due";
            if (trapped != faults) return "an exception, or none where the game's bytes have one";
            if (faults) {
              // Below the run's rsp lie Windows' records of each exception: the memory from the return address up.
              std::memcpy(game_arena.bytes.data(), memory.bytes.data(), ARENA_RSP);
              if (memory != game_arena) return "the memory of a run that stops at the store";
              uint32_t size = 0;
              std::memcpy(&size, memory.bytes.data() + ARENA_INPUT + append.size_at, sizeof(size));
              if (trap_code != EXCEPTION_ACCESS_VIOLATION || trap_address != kernels + append.kernel + append.kernel_store
                  || game_trap != reinterpret_cast<uintptr_t>(game_function) + (append.store - range.lo)) {
                return "where the run without storage stops";
              }
              return ((size == list.size) ? nullptr : "the size of a list whose store faulted");
            }
            // Below the entry's rsp ours leaves what was there: the thunk's flags push in the first 8 bytes, the
            // fill below them. The game's five pushes go in the same 40 bytes.
            std::array<uint8_t, FRAME_BYTES> untouched = {};
            std::memset(untouched.data(), 0xa5, untouched.size());
            std::memcpy(untouched.data() + FRAME_BYTES - sizeof(in.flags), &in.flags, sizeof(in.flags));
            if (std::memcmp(memory.bytes.data() + ARENA_RSP - FRAME_BYTES, untouched.data(), untouched.size()) != 0) {
              return "the bytes below the entry's rsp (ours writes none)";
            }
            std::memcpy(game_arena.bytes.data() + ARENA_RSP - FRAME_BYTES, untouched.data(), untouched.size());
            if (memory != game_arena) return "the memory";
            return difference(game_out, out, append.flags_mask);
          };
          const auto report = [&](const char* differs, const char* what) {
            if (differs != nullptr) {
              std::printf("    %s differs: %s\n", append.name, differs);
            }
            expect(differs == nullptr, what);
          };
          const uint64_t list_address = memory_at(ARENA_INPUT);
          // 2^20 appends with room: a random size with a capacity above it over the whole range, the element's place
          // at each of 8 offsets in the arena, a random value (at each of 16 places); a new state every 4096.
          const char* random_differs = nullptr;
          for (uint32_t count = 0; count < (uint32_t{1} << 20) && random_differs == nullptr; ++count) {
            if ((count & 0xfff) == 0) {
              in = random_state();
            }
            const uint64_t value = random();
            uint8_t* const value_place = memory.bytes.data() + ARENA_R13 + ((count >> 3) & 15);
            std::memcpy(value_place, &value, sizeof(value));
            const uint32_t size = std::min(static_cast<uint32_t>(random()), 0xfffffffeU);
            const uint32_t capacity = size + 1 + static_cast<uint32_t>(random() % (0xffffffffU - size));
            random_differs = fast_differs(
                {.capacity = capacity,
                 .size = size,
                 .data = memory_at(ARENA_ROW + (count & 7)) - (append.element_bytes * uint64_t{size}),
                 .rsi = (append.by_address ? reinterpret_cast<uint64_t>(value_place) : value)},
                false);
            uint32_t size_after = 0;
            std::memcpy(&size_after, memory.bytes.data() + ARENA_INPUT + append.size_at, sizeof(size_after));
            if (random_differs == nullptr
                && (size_after != size + 1
                    || std::memcmp(memory.bytes.data() + ARENA_ROW + (count & 7), &value, append.element_bytes) != 0)) {
              random_differs = "the size or the element (both runs)";
            }
          }
          report(random_differs, "2^20 appends with room leave the game's registers and memory (the pointer list's "
                                 "its flags too), and nothing below the entry's rsp");
          // The edges: the last free element; the largest list; a list without storage at three sizes (the 16-bit
          // list: nothing stored, the size counts; the pointer list: both runs stop at the store); the element's
          // place on each byte of the list's own fields and around them, the size field among them (the element is
          // stored first, the size second); and (the 16-bit list) the value read from each of those bytes and from
          // around the element's own place.
          const uint64_t value_address = memory_at(ARENA_R13);
          const uint64_t plain_rsi = (append.by_address ? value_address : 0x1122334455667788);
          const char* edge_differs = fast_differs({.capacity = 8,
                                                   .size = 7,
                                                   .data = memory_at(ARENA_ROW) - (append.element_bytes * 7),
                                                   .rsi = plain_rsi},
                                                  false);
          if (edge_differs == nullptr) {
            edge_differs =
                fast_differs({.capacity = 0xffffffff,
                              .size = 0xfffffffe,
                              .data = memory_at(ARENA_ROW) - (append.element_bytes * uint64_t{0xfffffffe}),
                              .rsi = plain_rsi},
                             false);
          }
          for (const uint32_t size : {0U, 1U, 0x12345U}) {
            if (edge_differs != nullptr) break;
            edge_differs = fast_differs({.capacity = size + 1,
                                         .size = size,
                                         .data = uint64_t{0} - (append.element_bytes * uint64_t{size}),
                                         .rsi = plain_rsi},
                                        append.store != 0);
          }
          for (int64_t offset = -8; offset <= 0x20 && edge_differs == nullptr; ++offset) {
            for (const uint32_t size : {3U, 0x7fff0001U}) {
              if (edge_differs != nullptr) break;
              // The capacity is read before the element is stored: an element on it changes nothing of this call.
              edge_differs =
                  fast_differs({.capacity = size + 9,
                                .size = size,
                                .data = list_address + static_cast<uint64_t>(offset) - (append.element_bytes * uint64_t{size}),
                                .rsi = plain_rsi},
                               false);
              if (edge_differs == nullptr && append.by_address) {
                edge_differs = fast_differs({.capacity = size + 9,
                                             .size = size,
                                             .data = memory_at(ARENA_ROW) - (append.element_bytes * uint64_t{size}),
                                             .rsi = list_address + static_cast<uint64_t>(offset)},
                                            false);
              }
              if (edge_differs == nullptr && append.by_address) {
                edge_differs = fast_differs({.capacity = size + 9,
                                             .size = size,
                                             .data = memory_at(ARENA_ROW) - (append.element_bytes * uint64_t{size}),
                                             .rsi = memory_at(ARENA_ROW) + static_cast<uint64_t>(offset)},
                                            false);
              }
            }
          }
          report(edge_differs, "the last free element, the largest list, a list without storage, an element on the "
                               "list's own fields and a value read from them leave what the game's bytes leave");
          // A full list up to the jump back. The game's side: the site's three pushes, then the thunk. Ours: the
          // kernel as the block holds it, its jump-back quadword the thunk's pad (so this case sees the pushes and
          // the registers, not the jump's target: the grow runs below take the kernel's own).
          auto* slow_code = static_cast<uint8_t*>(api.code_near_game(append.pushes.size() + 5 + append.kernel_bytes));
          uint8_t* const slow_kernel = std::copy(append.pushes.begin(), append.pushes.end(), slow_code) + 5;
          jump_to_exit(slow_kernel - 5);
          std::memcpy(slow_kernel, at(kernels + append.kernel), append.kernel_bytes);
          std::memcpy(slow_kernel + append.kernel_bytes - sizeof(exit_pad), &exit_pad, sizeof(exit_pad));
          FlushInstructionCache(GetCurrentProcess(), slow_code, append.pushes.size() + 5 + append.kernel_bytes);
          const char* slow_differs = nullptr;
          for (const auto& [capacity, size] : std::initializer_list<std::pair<uint32_t, uint32_t>>{
                   {5, 5}, {4, 9}, {0, 0}, {0, 3}, {0xffffffff, 0xffffffff}, {1, 1}}) {
            if (slow_differs != nullptr) break;
            in = random_state();
            // A kernel that takes the append all the same stores into the arena.
            enter({.capacity = capacity,
                   .size = size,
                   .data = memory_at(ARENA_ROW) - (append.element_bytes * uint64_t{size}),
                   .rsi = plain_rsi});
            const Arena before = memory;
            CpuState game_out;
            const bool game_trapped = trapped_run(reinterpret_cast<uintptr_t>(slow_code), in, &game_out);
            const Arena game_arena = memory;
            memory = before;
            CpuState out;
            if (trapped_run(reinterpret_cast<uintptr_t>(slow_kernel), in, &out) || game_trapped) {
              slow_differs = "an exception";
              break;
            }
            // The kernel read the capacity into edx and, with storage, the size into ecx.
            const bool size_read = append.by_address || capacity != 0;
            if (out.gpr[RDX] != capacity || out.gpr[RCX] != (size_read ? uint64_t{size} : in.gpr[RCX])) {
              slow_differs = "rcx or rdx (the size and the capacity the kernel read)";
              break;
            }
            out.gpr[RCX] = game_out.gpr[RCX];
            out.gpr[RDX] = game_out.gpr[RDX];
            slow_differs = difference(game_out, out, 0);
            if (slow_differs == nullptr && game_out.gpr[RSP] != memory_at(ARENA_RSP) - 24) {
              slow_differs = "the game's three pushes (the test's own copy)";
            }
            if (slow_differs == nullptr && memory != game_arena) {
              slow_differs = "the memory (the three pushed registers)";
            }
          }
          report(slow_differs, "a full list (size at, above and without a capacity) reaches the jump back with the "
                               "game's three pushes on the stack and every register but rcx and rdx the game's");
          // A full list through the kernel's own jump back and the game's grow code, in the image. Both runs enter
          // the function's first byte: the game's six bytes there for the one, the written site for the other.
          std::array<uint8_t, sizeof(allocate_stand_in)> game_allocate = {};
          std::array<uint8_t, sizeof(release_stand_in)> game_release = {};
          std::memcpy(game_allocate.data(), at(ALLOCATE), game_allocate.size());
          std::memcpy(game_release.data(), at(RELEASE), game_release.size());
          std::memcpy(at(ALLOCATE), allocate_stand_in.data(), allocate_stand_in.size());
          std::memcpy(at(RELEASE), release_stand_in.data(), release_stand_in.size());
          FlushInstructionCache(GetCurrentProcess(), at(ALLOCATE), allocate_stand_in.size());
          FlushInstructionCache(GetCurrentProcess(), at(RELEASE), release_stand_in.size());
          const auto site_holds = [&](const uint8_t* bytes) {
            std::memcpy(at(site.address), bytes, site.length);
            FlushInstructionCache(GetCurrentProcess(), at(site.address), site.length);
          };
          const char* grow_differs = (site_written ? nullptr : "the written site (not run)");
          struct GrowCase {
            uint32_t capacity = 0;
            bool value_in_storage = false;
          };
          for (const GrowCase& grow_case :
               {GrowCase{.capacity = 0}, GrowCase{.capacity = 1}, GrowCase{.capacity = 2}, GrowCase{.capacity = 3},
                GrowCase{.capacity = 255}, GrowCase{.capacity = 4096}, GrowCase{.capacity = 1, .value_in_storage = true},
                GrowCase{.capacity = 255, .value_in_storage = true}}) {
            if (grow_differs != nullptr) break;
            // The value's place inside the old storage is the 16-bit list's case: the pointer list takes the value.
            if (grow_case.value_in_storage && !append.by_address) continue;
            in = random_state();
            *grow = {};
            grow->block = reinterpret_cast<uint64_t>(grow->fresh.data()) + 0x80;
            for (uint8_t& byte : grow->old_storage) {
              byte = static_cast<uint8_t>(random());
            }
            for (uint8_t& byte : grow->fresh) {
              byte = static_cast<uint8_t>(random());
            }
            const auto old_storage = reinterpret_cast<uint64_t>(grow->old_storage.data());
            enter({.capacity = grow_case.capacity,
                   .size = grow_case.capacity,
                   .data = ((grow_case.capacity != 0) ? old_storage : 0),
                   .rsi = (grow_case.value_in_storage
                               ? (old_storage + (append.element_bytes * uint64_t{grow_case.capacity / 2}))
                               : plain_rsi)});
            const Arena before = memory;
            const auto grow_before = std::make_unique<GrowMemory>(*grow);
            site_holds(site.window.data() + SITE_MARGIN);
            CpuState game_out;
            const bool game_trapped = trapped_run(site.address, in, &game_out);
            const Arena game_arena = memory;
            const auto game_grow = std::make_unique<GrowMemory>(*grow);
            memory = before;
            *grow = *grow_before;
            site_holds(ours.data());
            CpuState out;
            const bool trapped = trapped_run(site.address, in, &out);
            uint32_t size_after = 0;
            std::memcpy(&size_after, game_arena.bytes.data() + ARENA_INPUT + append.size_at, sizeof(size_after));
            uint64_t data_after = 0;
            std::memcpy(&data_after, game_arena.bytes.data() + ARENA_INPUT + append.data_at, sizeof(data_after));
            if (game_trapped || game_grow->allocations != 1 || size_after != grow_case.capacity + 1
                || data_after != game_grow->block
                || game_grow->allocated_bytes
                       != append.element_bytes * ((grow_case.capacity != 0) ? (2 * uint64_t{grow_case.capacity}) : 1)
                || game_grow->released != ((grow_case.capacity != 0) ? old_storage : 0)
                || std::memcmp(game_grow->fresh.data() + 0x80, grow_before->old_storage.data(),
                               append.element_bytes * grow_case.capacity)
                       != 0) {
              grow_differs = "the game's bytes do not grow the list (the test's own stand-ins)";
            } else if (trapped) {
              std::printf("    exception %#lx at %#zx\n", trap_code, trap_address);
              grow_differs = "an exception";
            } else if (const char* differs = difference(game_out, out, ~uint64_t{0}); differs != nullptr) {
              grow_differs = differs;
            } else if (memory != game_arena) {
              grow_differs = "the memory (the list or the stack)";
            } else if (!(*grow == *game_grow)) {
              grow_differs = "the new storage, the old one or the allocator's calls";
            }
          }
          std::memcpy(at(ALLOCATE), game_allocate.data(), game_allocate.size());
          std::memcpy(at(RELEASE), game_release.data(), game_release.size());
          FlushInstructionCache(GetCurrentProcess(), at(ALLOCATE), game_allocate.size());
          FlushInstructionCache(GetCurrentProcess(), at(RELEASE), game_release.size());
          report(grow_differs, "a full list, with and without storage, grows through the kernel's own jump back as "
                               "through the game's bytes: registers, flags, the list, the new storage, the "
                               "allocator's calls and the stack");
        }
        RemoveVectoredExceptionHandler(trap);
      }

      // The 16-byte copy site (the call-only form stlf_34f37f6 with a 1-byte nop): the generated row is the design's;
      // the written site, run to its window's end (the call, the kernel, the nop), leaves what the game's two
      // instructions leave: every general register, the flags, MXCSR, xmm0-15 and all memory, the 16 bytes at [rax]
      // those at [r14] before the run, at every distance of the two. Apart: the 8 bytes below rsp, where ours leaves
      // its return address, the nop's.
      {
        const Site& site = SITES[LABEL_STLF_34F37F6];
        const auto call = std::ranges::find(CALL_SITES, LABEL_STLF_34F37F6, &CallSite::label);
        const HeldRange& range = *std::ranges::find(HELD_RANGES, LABEL_STLF_34F37F6, &HeldRange::label);
        const uint8_t* game = maths_references + ((call - CALL_SITES.begin()) * MATHS_REFERENCE_BYTES);
        // movups xmm0, [r14]; movups [rax], xmm0
        constexpr std::array<uint8_t, 7> COPY = {0x41, 0x0f, 0x10, 0x06, 0x0f, 0x11, 0x00};
        constexpr size_t COPY_BYTES = 16;
        Expect(site.address == 0x34f37f6 && site.length == COPY.size() && site.kind == SITE_CALL
                   && site.row == ROW_GAME_CODE
                   && std::equal(COPY.begin(), COPY.end(), site.window.data() + SITE_MARGIN)
                   && call->form == FORM_STLF_34F37F6 && call->word_count == 0 && call->window_end == 0x34f37fd
                   && range.lo == 0x34f37f6 && range.hi == 0x34f37fd,
               "16-byte copy: the row, its call-only form and its held range are the design's");
        std::array<uint8_t, COPY.size()> ours = {};
        std::memcpy(ours.data(), at(site.address), ours.size());
        int32_t displacement = 0;
        std::memcpy(&displacement, ours.data() + 2, sizeof(displacement));
        // A site that holds other bytes is not run below (they may store anywhere).
        const bool site_written =
            ours[0] == 0xff && ours[1] == 0x15
            && site.address + game_code::CALL_SITE_SLOT_END + displacement
                   == slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[FORM_STLF_34F37F6])
            && ours[game_code::CALL_SITE_SLOT_END] == 0x90
            && std::memcmp(at(site.address - SITE_MARGIN), site.window.data(), SITE_MARGIN) == 0;
        Expect(site_written,
               "16-byte copy: the written site is the call through its own slot and the 1-byte nop, the bytes in "
               "front of it the game's");
        CpuState in = random_state();
        // One copy from `source` to `target` (arena offsets) on the game's bytes and on the written site.
        const auto copy_differs = [&](size_t source, size_t target, uint32_t mxcsr) -> const char* {
          if (!site_written) return "the written site (not run)";
          in.mxcsr = mxcsr;
          in.gpr[RSP] = arena_at(ARENA_RSP);
          in.gpr[R14] = arena_at(source);
          in.gpr[RAX] = arena_at(target);
          const Arena before = arena;
          CpuState game_out;
          run(reinterpret_cast<uintptr_t>(game), in, &game_out);
          Arena game_arena = arena;
          arena = before;
          CpuState out;
          run(site.address, in, &out);
          if (const char* differs = difference(game_out, out, ~uint64_t{0}); differs != nullptr) return differs;
          uint64_t return_address = 0;
          std::memcpy(&return_address, arena.bytes.data() + ARENA_RSP - 8, sizeof(return_address));
          if (return_address != site.address + game_code::CALL_SITE_SLOT_END) return "the return address below rsp";
          std::memcpy(game_arena.bytes.data() + ARENA_RSP - 8, &return_address, sizeof(return_address));
          if (arena != game_arena) return "the memory";
          if (std::memcmp(arena.bytes.data() + target, before.bytes.data() + source, COPY_BYTES) != 0) {
            return "the 16 bytes";
          }
          return nullptr;
        };
        // 2^20 copies of random bytes at each alignment of both, a new state every 4096; then each distance of the
        // two from 16 bytes below to 16 above, in each MXCSR state.
        const char* copy_differs_in = nullptr;
        for (uint32_t count = 0; count < (uint32_t{1} << 20) && copy_differs_in == nullptr; ++count) {
          if ((count & 0xfff) == 0) {
            in = random_state();
          }
          const std::array<uint64_t, 2> bytes = {random(), random()};
          std::memcpy(arena.bytes.data() + ARENA_R13 + (count & 15), bytes.data(), sizeof(bytes));
          copy_differs_in = copy_differs(ARENA_R13 + (count & 15), ARENA_ROW + ((count >> 4) & 15),
                                         mxcsr_states[count % mxcsr_states.size()]);
        }
        for (ptrdiff_t distance = -static_cast<ptrdiff_t>(COPY_BYTES); distance <= static_cast<ptrdiff_t>(COPY_BYTES);
             ++distance) {
          for (const uint32_t mxcsr : mxcsr_states) {
            if (copy_differs_in != nullptr) break;
            for (size_t index = 0; index < 3 * COPY_BYTES; ++index) {
              arena.bytes[ARENA_R13 - COPY_BYTES + index] = static_cast<uint8_t>(random());
            }
            copy_differs_in = copy_differs(ARENA_R13, static_cast<size_t>(ARENA_R13 + distance), mxcsr);
          }
        }
        if (copy_differs_in != nullptr) {
          std::printf("    16-byte copy differs: %s\n", copy_differs_in);
        }
        Expect(copy_differs_in == nullptr,
               "16-byte copy: 2^20 random copies at each alignment and every distance of the two blocks, in 17 MXCSR "
               "states, leave the game's registers, flags and memory");
        Expect(logged_line(stlf_kernels_line(kernels, game_code::SLOT_FORM_COUNT)),
               "16-byte copy: the init's line names the kernel's 28 bytes");
      }

      // The sort entry site (the call-only form sort_entry): the generated row is the design's; and from one state and
      // memory the site (the call, then the kernel) leaves what the game's two loads leave: r12 and rax the two
      // entities, every other general register, the flags, MXCSR, xmm0-15 and all memory, whatever the entities are
      // (the kernel's prefetches touch nothing: a null entity, or one that points nowhere). Apart: the 8 bytes below
      // rsp, where ours leaves its return address, the instruction behind the site.
      {
        const Site& site = SITES[LABEL_SORT_ENTRY_75A366];
        const auto call = std::ranges::find(CALL_SITES, LABEL_SORT_ENTRY_75A366, &CallSite::label);
        const HeldRange& range = *std::ranges::find(HELD_RANGES, LABEL_SORT_ENTRY_75A366, &HeldRange::label);
        const uint8_t* game = maths_references + ((call - CALL_SITES.begin()) * MATHS_REFERENCE_BYTES);
        // mov r12, [rbx]; mov rax, [r15]
        constexpr std::array<uint8_t, 6> ENTITY_LOADS = {0x4c, 0x8b, 0x23, 0x49, 0x8b, 0x07};
        Expect(site.address == 0x75a366 && site.length == ENTITY_LOADS.size() && site.kind == SITE_CALL
                   && site.row == ROW_GAME_CODE && site.group == site.label
                   && std::equal(ENTITY_LOADS.begin(), ENTITY_LOADS.end(), site.window.data() + SITE_MARGIN)
                   && call->form == FORM_SORT_ENTRY && call->word_count == 0 && call->window_end == 0x75a36c
                   && range.lo == 0x75a366 && range.hi == 0x75a36c,
               "sort entry: the row, its call-only form, its own group and its held range are the design's");
        std::array<uint8_t, ENTITY_LOADS.size()> ours = {};
        std::memcpy(ours.data(), at(site.address), ours.size());
        int32_t displacement = 0;
        std::memcpy(&displacement, ours.data() + 2, sizeof(displacement));
        // A site that holds other bytes is not run below (they may jump anywhere).
        const bool site_written =
            ours[0] == 0xff && ours[1] == 0x15
            && site.address + game_code::CALL_SITE_SLOT_END + displacement == slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[FORM_SORT_ENTRY])
            && std::memcmp(at(site.address - SITE_MARGIN), site.window.data(), SITE_MARGIN) == 0;
        Expect(site_written,
               "sort entry: the written site is the call through its own slot, the bytes in front of it the game's");
        CpuState in = random_state();
        // The two entity slots at `first` and `second` (arena offsets) on the game's bytes and on the written site.
        const auto entry_differs = [&](size_t first, size_t second, uint32_t mxcsr) -> const char* {
          if (!site_written) return "the written site (not run)";
          in.mxcsr = mxcsr;
          in.gpr[RSP] = arena_at(ARENA_RSP);
          in.gpr[RBX] = arena_at(first);
          in.gpr[R15] = arena_at(second);
          const Arena before = arena;
          // The 8 bytes below rsp are the run's own: the thunk loads the flags through them.
          const auto memory_kept = [&] {
            return std::equal(arena.bytes.begin(), arena.bytes.begin() + (ARENA_RSP - 8), before.bytes.begin())
                   && std::equal(arena.bytes.begin() + ARENA_RSP, arena.bytes.end(), before.bytes.begin() + ARENA_RSP);
          };
          CpuState game_out;
          run(reinterpret_cast<uintptr_t>(game), in, &game_out);
          if (!memory_kept()) return "the memory (the game's bytes)";
          uint64_t first_entity = 0;
          uint64_t second_entity = 0;
          std::memcpy(&first_entity, arena.bytes.data() + first, sizeof(first_entity));
          std::memcpy(&second_entity, arena.bytes.data() + second, sizeof(second_entity));
          if (game_out.gpr[R12] != first_entity || game_out.gpr[RAX] != second_entity) {
            return "the two entities (the game's bytes)";
          }
          CpuState out;
          run(site.address, in, &out);
          if (const char* state = difference(game_out, out, ~uint64_t{0}); state != nullptr) return state;
          if (!memory_kept()) return "the memory";
          uint64_t return_address = 0;
          std::memcpy(&return_address, arena.bytes.data() + ARENA_RSP - 8, sizeof(return_address));
          if (return_address != site.address + site.length) return "the return address below rsp";
          return nullptr;
        };
        // 2^20 pairs of random entities at each alignment of both slots, a new state every 4096; then the entities'
        // edge values in every pair, one slot for both too, in each MXCSR state.
        const char* entry_differs_in = nullptr;
        for (uint32_t count = 0; count < (uint32_t{1} << 20) && entry_differs_in == nullptr; ++count) {
          if ((count & 0xfff) == 0) {
            in = random_state();
          }
          const std::array<uint64_t, 2> entities = {random(), random()};
          std::memcpy(arena.bytes.data() + ARENA_ROW + (count & 7), &entities[0], sizeof(uint64_t));
          std::memcpy(arena.bytes.data() + ARENA_R13 + ((count >> 3) & 7), &entities[1], sizeof(uint64_t));
          entry_differs_in = entry_differs(ARENA_ROW + (count & 7), ARENA_R13 + ((count >> 3) & 7),
                                           mxcsr_states[count % mxcsr_states.size()]);
        }
        // Null, the last addresses whose position lines exist or wrap, a non-canonical address, the arena itself.
        const std::array<uint64_t, 6> entity_edges = {
            0, ~uint64_t{0}, ~uint64_t{0x77}, uint64_t{1} << 47, 0x8000'0000'0000'0000, arena_at(ARENA_R15)};
        for (const uint64_t first_entity : entity_edges) {
          for (const uint64_t second_entity : entity_edges) {
            for (const uint32_t mxcsr : mxcsr_states) {
              if (entry_differs_in != nullptr) break;
              std::memcpy(arena.bytes.data() + ARENA_ROW, &first_entity, sizeof(first_entity));
              std::memcpy(arena.bytes.data() + ARENA_R13, &second_entity, sizeof(second_entity));
              entry_differs_in = entry_differs(ARENA_ROW, ARENA_R13, mxcsr);
              if (entry_differs_in == nullptr) {
                entry_differs_in = entry_differs(ARENA_ROW, ARENA_ROW, mxcsr);
              }
            }
          }
        }
        if (entry_differs_in != nullptr) {
          std::printf("    sort entry differs: %s\n", entry_differs_in);
        }
        Expect(entry_differs_in == nullptr,
               "sort entry: 2^20 random entity pairs at each alignment and every pair of the entities' edge values, "
               "in 17 MXCSR states, leave the game's registers, flags and memory");
        char kernel_line[96];
        std::snprintf(kernel_line, sizeof(kernel_line), "renodx_attila64: game code: sort entry kernel %#zx (33 bytes)",
                      kernels + game_code::SORT_ENTRY_ENTRY);
        Expect(logged_line(kernel_line), "sort entry: the init's line names the kernel's 33 bytes");
      }

      // The line-of-sight multiply sites (the call-only forms stlf_dcd0eb, stlf_dcd785, stlf_dcd83e): the generated
      // rows are the design's; and from one state and memory each written site, run to its window's end (the call,
      // the kernel, the nop), leaves what the game's two instructions leave: every general register, the flags,
      // MXCSR, xmm0-15 and all memory. Apart: the kernel's own register, which holds the multiply's operand afterwards
      // (dead behind the window: the generator's proof), and the 8 bytes below rsp, where ours leaves its return
      // address, the nop's. With no exception masked the multiply may raise one on the game's bytes: the copies are
      // then equal when ours raises the same one (its code, MXCSR's flag bits in the faulting context), each at its
      // own mulps: the game's first instruction, the kernel's at `kernel_multiply`.
      {
        struct MultiplyRow {
          SiteLabel label = LABEL_COUNT;
          MathsForm form = FORM_COUNT;
          uint32_t address = 0;
          uint8_t length = 0;
          std::array<uint8_t, 16> game = {};
          std::array<uint8_t, 10> pad = {};
          size_t slot = 0;
          uint8_t kernel_register = 0;
          size_t kernel_multiply = 0;
        };
        static constexpr std::array<MultiplyRow, 3> MULTIPLY_ROWS = {{
            // mulps xmm0, [rsp + 0x50]; movaps [rsp + 0x50], xmm0
            {.label = LABEL_STLF_DCD0EB,
             .form = FORM_STLF_DCD0EB,
             .address = 0xdcd0eb,
             .length = 10,
             .game = {0x0f, 0x59, 0x44, 0x24, 0x50, 0x0f, 0x29, 0x44, 0x24, 0x50},
             .pad = {0x0f, 0x1f, 0x40, 0x00},
             .slot = 0x50,
             .kernel_register = 1,
             .kernel_multiply = 0x1e},
            // mulps xmm0, [rsp + 0xa0]; movaps [rsp + 0xa0], xmm0
            {.label = LABEL_STLF_DCD785,
             .form = FORM_STLF_DCD785,
             .address = 0xdcd785,
             .length = 16,
             .game = {0x0f, 0x59, 0x84, 0x24, 0xa0, 0x00, 0x00, 0x00, 0x0f, 0x29, 0x84, 0x24, 0xa0, 0x00, 0x00, 0x00},
             .pad = {0x66, 0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
             .slot = 0xa0,
             .kernel_register = 1,
             .kernel_multiply = 0x2a},
            // mulps xmm0, [rsp + 0x90]; movaps [rsp + 0x90], xmm0
            {.label = LABEL_STLF_DCD83E,
             .form = FORM_STLF_DCD83E,
             .address = 0xdcd83e,
             .length = 16,
             .game = {0x0f, 0x59, 0x84, 0x24, 0x90, 0x00, 0x00, 0x00, 0x0f, 0x29, 0x84, 0x24, 0x90, 0x00, 0x00, 0x00},
             .pad = {0x66, 0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
             .slot = 0x90,
             .kernel_register = 8,
             .kernel_multiply = 0x2e},
        }};
        // The runs' memory is their own, with room below rsp for an exception's frame.
        struct MultiplyMemory {
          alignas(64) std::array<uint8_t, 0x8000> bytes = {};
        };
        constexpr size_t MULTIPLY_RSP = 0x7000;
        constexpr uint32_t MXCSR_FLAG_BITS = 0x3f;
        static MultiplyMemory multiply_memory;
        static MultiplyMemory multiply_before;
        static MultiplyMemory multiply_game;
        std::mt19937_64 multiply_random(0x5eed12c);
        for (uint8_t& byte : multiply_before.bytes) {
          byte = static_cast<uint8_t>(multiply_random());
        }
        void* trap = AddVectoredExceptionHandler(1, TrapAnyException);
        for (const MultiplyRow& row : MULTIPLY_ROWS) {
          const Site& site = SITES[row.label];
          const auto call = std::ranges::find(CALL_SITES, row.label, &CallSite::label);
          const HeldRange& range = *std::ranges::find(HELD_RANGES, row.label, &HeldRange::label);
          const auto game = reinterpret_cast<uintptr_t>(maths_references
                                                        + ((call - CALL_SITES.begin()) * MATHS_REFERENCE_BYTES));
          const uintptr_t kernel = kernels + game_code::MATHS_ENTRIES[row.form];
          Expect(site.address == row.address && site.length == row.length && site.kind == SITE_CALL
                     && site.row == ROW_GAME_CODE && site.group == site.label
                     && std::equal(row.game.begin(), row.game.begin() + row.length, site.window.data() + SITE_MARGIN)
                     && call->form == row.form && call->word_count == 0
                     && call->window_end == row.address + row.length && range.lo == row.address
                     && range.hi == row.address + row.length,
                 "multiply: the row, its call-only form, its own group and its held range are the design's");
          std::array<uint8_t, 16> ours = {};
          std::memcpy(ours.data(), at(site.address), row.length);
          int32_t displacement = 0;
          std::memcpy(&displacement, ours.data() + 2, sizeof(displacement));
          // A site that holds other bytes is not run below (they may store anywhere).
          const bool site_written =
              ours[0] == 0xff && ours[1] == 0x15
              && site.address + game_code::CALL_SITE_SLOT_END + displacement
                     == slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[row.form])
              && std::equal(ours.begin() + game_code::CALL_SITE_SLOT_END, ours.begin() + row.length, row.pad.begin())
              && std::memcmp(at(site.address - SITE_MARGIN), site.window.data(), SITE_MARGIN) == 0;
          Expect(site_written,
                 "multiply: the written site is the call through its own slot and its one nop, the bytes in front of "
                 "it the game's");
          // One case on the game's bytes and on the second copy (the written site, or the game's bytes again): xmm0 =
          // `factor`, the 16 bytes at the window's slot = `vector`. `equal_by_rule`: counted when the game's multiply
          // raised a floating-point exception with none masked and the second copy raised the same one.
          const auto multiply_differs = [&](bool second_ours, const std::array<uint32_t, 4>& factor,
                                            const std::array<uint32_t, 4>& vector, uint32_t mxcsr,
                                            uint32_t* equal_by_rule) -> const char* {
            if (!site_written) return "the written site (not run)";
            CpuState in = random_state_from(&multiply_random);
            in.mxcsr = mxcsr;
            in.gpr[RSP] = reinterpret_cast<uintptr_t>(multiply_memory.bytes.data() + MULTIPLY_RSP);
            std::memcpy(in.xmm[0].data(), factor.data(), sizeof(factor));
            const auto run_copy = [&](uintptr_t target, CpuState* out) {
              multiply_memory = multiply_before;
              std::memcpy(multiply_memory.bytes.data() + MULTIPLY_RSP + row.slot, vector.data(), sizeof(vector));
              trap_code = 0;
              trap_armed = true;
              run(target, in, out);
              trap_armed = false;
            };
            CpuState game_out;
            run_copy(game, &game_out);
            const DWORD game_exception = trap_code;
            const uintptr_t game_address = trap_address;
            const uint32_t game_flags = trap_mxcsr & MXCSR_FLAG_BITS;
            multiply_game = multiply_memory;
            CpuState out;
            run_copy((second_ours ? uintptr_t{site.address} : game), &out);
            if (game_exception != 0) {
              const bool floating_point =
                  game_exception == static_cast<DWORD>(STATUS_FLOAT_MULTIPLE_TRAPS)
                  || game_exception == static_cast<DWORD>(STATUS_FLOAT_MULTIPLE_FAULTS)
                  || (game_exception >= EXCEPTION_FLT_DENORMAL_OPERAND && game_exception <= EXCEPTION_FLT_UNDERFLOW);
              if (mxcsr != 0 || !floating_point || game_address != game) {
                return "an exception on the game's bytes that is not its multiply's with no exception masked";
              }
              if (trap_code != game_exception
                  || trap_address != (second_ours ? (kernel + row.kernel_multiply) : game)
                  || (trap_mxcsr & MXCSR_FLAG_BITS) != game_flags) {
                return "not the game's exception (its code and MXCSR flags, at the copy's own multiply)";
              }
              ++*equal_by_rule;
              return nullptr;
            }
            if (trap_code != 0) return "an exception the game's bytes do not raise";
            if (second_ours) {
              out.xmm[row.kernel_register] = game_out.xmm[row.kernel_register];
              uint64_t return_address = 0;
              std::memcpy(&return_address, multiply_memory.bytes.data() + MULTIPLY_RSP - 8, sizeof(return_address));
              if (return_address != site.address + game_code::CALL_SITE_SLOT_END) return "the return address below rsp";
              std::memcpy(multiply_memory.bytes.data() + MULTIPLY_RSP - 8,
                          multiply_game.bytes.data() + MULTIPLY_RSP - 8, sizeof(return_address));
            }
            if (const char* state = difference(game_out, out, ~uint64_t{0}); state != nullptr) return state;
            if (multiply_memory.bytes != multiply_game.bytes) return "the memory";
            return nullptr;
          };
          const char* same_differs = nullptr;
          const char* ours_differs = nullptr;
          // With no exception masked: the cases the rule above made equal, on each pair of copies, and the cases that
          // ran to the window's end on ours; with exceptions masked the rule must make none equal.
          uint32_t same_by_rule = 0;
          uint32_t ours_by_rule = 0;
          uint32_t masked_by_rule = 0;
          uint32_t reached = 0;
          const auto both = [&](const std::array<uint32_t, 4>& factor, const std::array<uint32_t, 4>& vector,
                                uint32_t mxcsr) {
            if (same_differs == nullptr) {
              same_differs =
                  multiply_differs(false, factor, vector, mxcsr, ((mxcsr == 0) ? &same_by_rule : &masked_by_rule));
            }
            if (ours_differs == nullptr) {
              uint32_t* const count = ((mxcsr == 0) ? &ours_by_rule : &masked_by_rule);
              const uint32_t before = *count;
              ours_differs = multiply_differs(true, factor, vector, mxcsr, count);
              if (ours_differs != nullptr) {
                std::printf("    factor %#x %#x %#x %#x, vector %#x %#x %#x %#x, MXCSR %#x, exception %#lx at %#zx\n",
                            factor[0], factor[1], factor[2], factor[3], vector[0], vector[1], vector[2], vector[3],
                            mxcsr, trap_code, trap_address);
              } else if (mxcsr == 0 && *count == before) {
                ++reached;
              }
            }
          };
          // Every pair of the floats' edge classes (two NaNs among them) in all four lanes at once, so that a pair
          // that raises nothing reaches the window's end with no exception masked too; then each lane its own pair.
          for (size_t first = 0; first < FLOAT_EDGES.size(); ++first) {
            for (size_t second = 0; second < FLOAT_EDGES.size(); ++second) {
              std::array<uint32_t, 4> factor = {};
              std::array<uint32_t, 4> vector = {};
              for (size_t lane = 0; lane < 4; ++lane) {
                factor[lane] = FLOAT_EDGES[(first + lane) % FLOAT_EDGES.size()];
                vector[lane] = FLOAT_EDGES[(second + (3 * lane)) % FLOAT_EDGES.size()];
              }
              for (const uint32_t mxcsr : mxcsr_states) {
                both({FLOAT_EDGES[first], FLOAT_EDGES[first], FLOAT_EDGES[first], FLOAT_EDGES[first]},
                     {FLOAT_EDGES[second], FLOAT_EDGES[second], FLOAT_EDGES[second], FLOAT_EDGES[second]}, mxcsr);
                both(factor, vector, mxcsr);
              }
            }
          }
          for (uint32_t count = 0; count < (uint32_t{1} << 14); ++count) {
            std::array<uint32_t, 4> factor = {};
            std::array<uint32_t, 4> vector = {};
            for (size_t lane = 0; lane < 4; ++lane) {
              factor[lane] = static_cast<uint32_t>(multiply_random());
              vector[lane] = static_cast<uint32_t>(multiply_random());
            }
            both(factor, vector, mxcsr_states[count % mxcsr_states.size()]);
          }
          if (same_differs != nullptr || ours_differs != nullptr) {
            std::printf("    %s differs: game twice: %s; ours: %s\n", LABEL_WORDS[row.label],
                        ((same_differs != nullptr) ? same_differs : "-"),
                        ((ours_differs != nullptr) ? ours_differs : "-"));
          }
          std::printf(
              "    %s: with no exception masked %u case(s) stop at the multiply (game twice %u), %u reach the "
              "window's end\n",
              LABEL_WORDS[row.label], ours_by_rule, same_by_rule, reached);
          Expect(same_differs == nullptr, "multiply: the game's bytes run twice differ in nothing");
          Expect(ours_differs == nullptr,
                 "multiply: every pair of the floats' edge classes, in all lanes at once and lane by lane, and 2^14 "
                 "random pairs in 17 MXCSR states leave the game's registers, flags, MXCSR and memory, the kernel's "
                 "own register apart");
          Expect(masked_by_rule == 0 && same_by_rule == ours_by_rule && same_by_rule != 0 && reached != 0,
                 "multiply: with no exception masked the same cases stop at the multiply on both pairs of copies and "
                 "a case reaches the window's end; with exceptions masked none stops");
        }
        RemoveVectoredExceptionHandler(trap);
        Expect(logged_line(stlf_kernels_line(kernels, game_code::SLOT_FORM_COUNT)) && !Logged("stlf sse4.1 forms"),
               "multiply: the init's line names the four store-forward kernels and their bytes; with no test key in "
               "the ini the SSE4.1 forms are asked for");
      }

      // The rewrites in place: each site holds its bytes (what they leave: the cell copy's cases below).
      Expect(std::ranges::all_of(CODE_PATCHES,
                                 [&](const CodePatch& patch) {
                                   const Site& site = SITES[patch.label];
                                   return std::memcmp(at(site.address), patch.bytes.data(), site.length) == 0
                                          && logged_line(site_line(site, "applied"));
                                 }),
             "maths: each rewrite in place holds its bytes");

      // 2^20 inputs a form, strided over all float bits (atan2's x by a multiplicative hash of the count, atan_i16's
      // int16 1).
      for (const MathsForm form : {FORM_ATAN2, FORM_SINCOS, FORM_ATAN_I16, FORM_SIN, FORM_ATAN2_LRINT}) {
        uint32_t differing = 0;
        uint32_t fast = 0;
        for (uint32_t count = 0; count < (uint32_t{1} << 20); ++count) {
          const WindowRun window =
              window_run(first_of(form), {count * 4099U, ((form == FORM_ATAN_I16) ? 1U : (count * 0x9e3779b1U))},
                         plain, CONTROL_WORD_DEFAULT);
          differing += (window.differs != nullptr) ? 1 : 0;
          fast += (window.path == 'f') ? 1 : 0;
        }
        std::printf("    %s: 2^20 strided inputs, %u differ, %u on the fast path\n", FORM_WORDS[form], differing, fast);
        Expect(differing == 0 && fast > (uint32_t{1} << 18),
               "maths: 2^20 strided inputs give the game's floats (atan2_lrint: and ints) and state, a quarter or "
               "more on the fast path");
      }
    }
  }
  // The cell copy (two rewrites in place that follow each other, and the check site behind them): the generated rows
  // hold the bytes as they were designed, and the game's whole function, entered as a caller enters it and left by its
  // ret, leaves the same registers, flags and memory with both rewrites in the mapped image as with the game's bytes.
  // Apart: rcx, which a callee may change, holds the cell's high dword where the game's holds the whole cell.
  std::printf("  the cell copy\n");
  {
    constexpr uintptr_t CELL_PUSH = 0x3064ce0;
    constexpr std::array<uint8_t, 13> FIRST_GAME = {0x48, 0x8d, 0x04, 0xcd, 0x00, 0x00, 0x00,
                                                    0x00, 0x49, 0x03, 0x44, 0x24, 0x08};
    // imul rax, rcx, 8; add rax, [r12 + 8]; je 0x3064d14; nop
    constexpr std::array<uint8_t, 13> FIRST_OURS = {0x48, 0x6b, 0xc1, 0x08, 0x49, 0x03, 0x44,
                                                    0x24, 0x08, 0x74, 0x0e, 0x66, 0x90};
    constexpr std::array<uint8_t, 12> SECOND_GAME = {0x0f, 0x84, 0xfd, 0x00, 0x00, 0x00,
                                                     0x49, 0x8b, 0x0e, 0x48, 0x89, 0x08};
    // mov ecx, [r14]; mov [rax], ecx; mov ecx, [r14 + 4]; mov [rax + 4], ecx
    constexpr std::array<uint8_t, 12> SECOND_OURS = {0x41, 0x8b, 0x0e, 0x89, 0x08, 0x41,
                                                     0x8b, 0x4e, 0x04, 0x89, 0x48, 0x04};
    constexpr std::array<uint8_t, 5> JUMP_GAME = {0xe9, 0xf2, 0x00, 0x00, 0x00};
    const Site& first = SITES[LABEL_CELL_COPY_3064CFB];
    const Site& second = SITES[LABEL_CELL_COPY_3064D08];
    const Site& jump = SITES[LABEL_CELL_JMP_3064D14];
    const CodePatch& first_patch = *std::ranges::find(CODE_PATCHES, LABEL_CELL_COPY_3064CFB, &CodePatch::label);
    const CodePatch& second_patch = *std::ranges::find(CODE_PATCHES, LABEL_CELL_COPY_3064D08, &CodePatch::label);
    Expect(first.address == 0x3064cfb && first.length == FIRST_GAME.size() && first.kind == SITE_PATCH
               && first.row == ROW_GAME_CODE
               && std::equal(FIRST_GAME.begin(), FIRST_GAME.end(), first.window.data() + SITE_MARGIN)
               && std::equal(FIRST_OURS.begin(), FIRST_OURS.end(), first_patch.bytes.data())
               && second.address == 0x3064d08 && second.length == SECOND_GAME.size() && second.kind == SITE_PATCH
               && second.row == ROW_GAME_CODE
               && std::equal(SECOND_GAME.begin(), SECOND_GAME.end(), second.window.data() + SITE_MARGIN)
               && std::equal(SECOND_OURS.begin(), SECOND_OURS.end(), second_patch.bytes.data())
               && jump.address == 0x3064d14 && jump.length == JUMP_GAME.size() && jump.kind == SITE_CHECK
               && jump.row == ROW_GAME_CODE
               && std::equal(JUMP_GAME.begin(), JUMP_GAME.end(), jump.window.data() + SITE_MARGIN),
           "cell copy: the three rows and the bytes written are the design's");
    // The two sites in the image as the game has them, or as the plugin writes them (with a mutant's bytes over ours).
    const auto write_sites = [&](bool ours) {
      std::memcpy(at(first.address), (ours ? first_patch.bytes.data() : (first.window.data() + SITE_MARGIN)),
                  first.length);
      std::memcpy(at(second.address), (ours ? second_patch.bytes.data() : (second.window.data() + SITE_MARGIN)),
                  second.length);
      if (ours && cell_mutant != nullptr) {
        uint8_t* const replaced = at(SITES[cell_mutant->label].address + cell_mutant->offset);
        if (std::memcmp(replaced, cell_mutant->original.data(), cell_mutant->size) != 0) {
          Expect(false, "mutant: the rewrite holds the bytes the mutant replaces");
        }
        std::memcpy(replaced, cell_mutant->bytes.data(), cell_mutant->size);
      }
      FlushInstructionCache(GetCurrentProcess(), at(first.address), first.length + second.length);
    };
    // One call of the function on each byte set from the same state and memory: rdi = the vector {capacity, size,
    // data} in the arena, rsi = the cell, the return address the thunk's pad. What ours left other than the game's
    // (nullptr: nothing), a fault of either, or a wrong answer: the size one more, and where the call copies
    // (`copies`) the cell in its element. A store to memory without access ends the call as a fault, not the test.
    struct CellCall {
      uint32_t capacity = 0;
      uint32_t size = 0;
      uint64_t data = 0;
      uintptr_t cell_address = 0;
      bool copies = false;
    };
    const auto cell_differs = [&](const CellCall& call) -> const char* {
      CpuState in = random_state();
      in.gpr[RSP] = arena_at(ARENA_RSP);
      in.gpr[RDI] = arena_at(ARENA_INPUT);
      in.gpr[RSI] = call.cell_address;
      std::memcpy(arena.bytes.data() + ARENA_RSP, &exit_pad, sizeof(exit_pad));
      std::memcpy(arena.bytes.data() + ARENA_INPUT, &call.capacity, sizeof(call.capacity));
      std::memcpy(arena.bytes.data() + ARENA_INPUT + 4, &call.size, sizeof(call.size));
      std::memcpy(arena.bytes.data() + ARENA_INPUT + 8, &call.data, sizeof(call.data));
      uint64_t cell = 0;
      std::memcpy(&cell, at(call.cell_address), sizeof(cell));
      const Arena before = arena;
      CpuState game_out;
      write_sites(false);
      fault_seen = false;
      fault_expected = true;
      run(CELL_PUSH, in, &game_out);
      fault_expected = false;
      if (fault_seen) return "the game's bytes fault";
      const Arena game_arena = arena;
      arena = before;
      CpuState out;
      write_sites(true);
      fault_expected = true;
      run(CELL_PUSH, in, &out);
      fault_expected = false;
      if (fault_seen) return "our bytes fault";
      if (call.copies) {
        if (game_out.gpr[RCX] != cell || out.gpr[RCX] != (cell >> 32)) return "rcx (the cell, or its high dword)";
        out.gpr[RCX] = cell;
      }
      if (const char* differs = difference(game_out, out, ~uint64_t{0}); differs != nullptr) return differs;
      if (arena != game_arena) return "the memory";
      uint32_t size = 0;
      std::memcpy(&size, arena.bytes.data() + ARENA_INPUT + 4, sizeof(size));
      if (size != call.size + 1) return "the size";
      if (call.copies && std::memcmp(at(call.data + (8 * uint64_t{call.size})), &cell, sizeof(cell)) != 0) {
        return "the element";
      }
      return nullptr;
    };
    const auto cell_expect = [](const char* differs, const char* what) {
      if (differs != nullptr) {
        std::printf("    differs: %s\n", differs);
      }
      Expect(differs == nullptr, what);
    };
    void* handler = AddVectoredExceptionHandler(1, ResumeAfterFault);
    const char* fast_differs = nullptr;
    for (uint32_t count = 0; count < (uint32_t{1} << 20) && fast_differs == nullptr; ++count) {
      const size_t source = ARENA_R15 + ALIGNMENTS[count % 3];
      const uintptr_t element = arena_at(ARENA_R13 + ALIGNMENTS[(count / 3) % 3]);
      const uint64_t cell = random();
      std::memcpy(arena.bytes.data() + source, &cell, sizeof(cell));
      // A size whose wrong multiple still lies in the arena.
      const auto size = static_cast<uint32_t>(random() & 0x3f);
      fast_differs = cell_differs({.capacity = size + 1 + static_cast<uint32_t>(random() & 0xffffff),
                                   .size = size,
                                   .data = element - (8 * uint64_t{size}),
                                   .cell_address = arena_at(source),
                                   .copies = true});
    }
    cell_expect(fast_differs,
                "cell copy: 2^20 calls with room copy the cell as the game's bytes do, at each alignment "
                "of the cell and of the element");
    const char* own_differs = nullptr;
    for (uint32_t count = 0; count < (uint32_t{1} << 10) && own_differs == nullptr; ++count) {
      const uintptr_t element = arena_at(ARENA_R13 + ALIGNMENTS[count % 3]);
      const auto size = static_cast<uint32_t>(random() & 0x3f);
      own_differs = cell_differs({.capacity = size + 1,
                                  .size = size,
                                  .data = element - (8 * uint64_t{size}),
                                  .cell_address = element,
                                  .copies = true});
    }
    cell_expect(own_differs, "cell copy: a cell that is its own element stays");
    // No element storage (data 0 and size 0, or the sum wrapping to 0): nothing is stored, rcx the game's too.
    const char* null_differs = nullptr;
    for (uint32_t count = 0; count < (uint32_t{1} << 10) && null_differs == nullptr; ++count) {
      const auto size = ((count < 16) ? 0U : static_cast<uint32_t>((random() & 0x7ffffffe) + 1));
      null_differs = cell_differs({.capacity = size + 1 + ((count < 16) ? count : 0U),
                                   .size = size,
                                   .data = uint64_t{0} - (8 * uint64_t{size}),
                                   .cell_address = arena_at(ARENA_R15)});
    }
    cell_expect(null_differs, "cell copy: without element storage nothing is stored, as in the game's bytes");
    RemoveVectoredExceptionHandler(handler);
    write_sites(false);
  }
  if (mutant != nullptr || cell_mutant != nullptr || multiply_mutant != nullptr) {
    std::printf("%s: %d checks, %d failure(s) (mutant %ls: the long runs are not run)\n",
                ((failures == 0) ? "PASS" : "FAIL"), checks, failures, argv[4]);
    return failures;
  }
  {
    // The loader's page without room for the first request (119 bytes): the next one, the thirteen other forms' slots
    // alone (111 bytes), and the sites written all the same, atan2_lrint's as plain atan2.
    write_ini(true, true);
    const size_t used_before = near_code_used;
    failing_code_calls = 0b10;
    const auto [plugin, result] = init_case(L"maths_small_slots", 0);
    const auto [slots, kernels] = maths_placed();
    // 111: 7 bytes of alignment and the 13 other forms' slots, as without atan2_lrint.
    Expect(result == 0 && failing_code_calls == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && kernels != 0
               && slots % sizeof(uintptr_t) == 0
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes + 111,
           "maths: without room for atan2_lrint's slot the other forms' slots take their own bytes only, the sites "
           "are written");
    Expect(Logged("slots asked 111 B, granted 13 of 13 forms)"),
           "maths: the append kernels' line names that request and every form granted");
    // That grant has no room for atan2_lrint's slot: its sites are plain atan2 sites, said in one line, and the
    // block still holds the core's edits (the kernels are placed before the slots are asked for).
    Expect(kernels != 0 && lrint_placed().second == 0
               && logged_count("renodx_attila64: game code: x87 maths: atan2_lrint off (no room for its slot), its 10 "
                               "sites as atan2")
                      == 1
               && lrint_sites_hold(false, [slots = slots](const Site&) { return slots; })
               && std::ranges::all_of(CALL_SITES,
                                      [&](const CallSite& call) {
                                        return logged_line(site_line(SITES[call.label], "applied"));
                                      })
               && block_is(kernels, game_code::KERNEL_BLOCK_LRINT),
           "maths: in the other forms' own grant atan2_lrint has no slot: its sites are written as atan2 sites through "
           "atan2's slot to their atan2 windows' ends, in one line; every site is applied");
    if (kernels != 0 && plugin.game_started != nullptr) {
      // The slots are part of the game-start check: no line while each holds its kernel's address; one that changed
      // after the init is said in its form's word, once, and the row counts as changed.
      plugin.game_started(&api);
      const bool unchanged = plugin.block->rows_changed.load() == 0 && !Logged("x87 maths slot ");
      auto* slot = reinterpret_cast<uint8_t*>(slots + (game_code::FORM_SLOT[FORM_SINCOS] * sizeof(uintptr_t)));
      DWORD protection = 0;
      VirtualProtect(slot, 1, PAGE_EXECUTE_READWRITE, &protection);
      *slot ^= 1;
      plugin.game_started(&api);
      *slot ^= 1;
      VirtualProtect(slot, 1, protection, &protection);
      Expect(unchanged && (plugin.block->rows_changed.load() & GAME_CODE) != 0
                 && logged_count("renodx_attila64: x87 maths slot sincos changed after we wrote it") == 1
                 && !Logged("x87 maths slot atan2") && !Logged("x87 maths slot sort_result"),
             "maths, game start: the slots unchanged give no line; a changed slot is seen, in its form's word");
      // The call-only form's slot is looked at as the maths forms' are.
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      auto* sort_slot = reinterpret_cast<uint8_t*>(slots + (game_code::FORM_SLOT[FORM_SORT_RESULT] * sizeof(uintptr_t)));
      VirtualProtect(sort_slot, 1, PAGE_EXECUTE_READWRITE, &protection);
      *sort_slot ^= 1;
      plugin.game_started(&api);
      *sort_slot ^= 1;
      VirtualProtect(sort_slot, 1, protection, &protection);
      Expect(logged_count("renodx_attila64: x87 maths slot sort_result changed after we wrote it") == 1
                 && !Logged("x87 maths slot sincos"),
             "maths, game start: the sort result's changed slot is seen too, once, in its form's word");
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      auto* entry_slot = reinterpret_cast<uint8_t*>(slots + (game_code::FORM_SLOT[FORM_PB_ENT] * sizeof(uintptr_t)));
      VirtualProtect(entry_slot, 1, PAGE_EXECUTE_READWRITE, &protection);
      *entry_slot ^= 1;
      plugin.game_started(&api);
      *entry_slot ^= 1;
      VirtualProtect(entry_slot, 1, protection, &protection);
      Expect(logged_count("renodx_attila64: x87 maths slot pb_ent changed after we wrote it") == 1
                 && !Logged("x87 maths slot sort_result"),
             "maths, game start: the entry copy's changed slot is seen too, once, in its form's word");
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      auto* copy_slot = reinterpret_cast<uint8_t*>(slots + (game_code::FORM_SLOT[FORM_STLF_34F37F6] * sizeof(uintptr_t)));
      VirtualProtect(copy_slot, 1, PAGE_EXECUTE_READWRITE, &protection);
      *copy_slot ^= 1;
      plugin.game_started(&api);
      *copy_slot ^= 1;
      VirtualProtect(copy_slot, 1, protection, &protection);
      Expect(logged_count("renodx_attila64: x87 maths slot stlf_34f37f6 changed after we wrote it") == 1
                 && !Logged("x87 maths slot pb_ent"),
             "maths, game start: the 16-byte copy's changed slot is seen too, once, in its form's word");
    }
    if (kernels != 0) {
      maths_ready(kernels);
      const WindowRun window = window_run(0, MATHS_FAST[as_atan2(CALL_SITES[0].form)], random_state(), CONTROL_WORD_DEFAULT);
      Expect(window.differs == nullptr && window.path == 'f', "maths: a site through such slots runs the fast path");
    }
  }
  // The first request's grant (119 bytes) at each of the 8 places of its start in a qword (the fake loader passes
  // over `skip` bytes first): the thirteen other forms' slots at the grant's next 8 bytes, atan2_lrint's right behind
  // them, inside the grant at each place. Only the 112 bytes of the slots are written: the rest of the grant and the
  // 8 bytes on either side of it stay as they were (0xcc, set here before the init). Then once with the test arm off:
  // no first request, the next one (111 bytes) granted, nothing behind the 13 slots, the sites plain, the block
  // without the edits.
  struct SlotsCase {
    const wchar_t* folder = nullptr;
    size_t grant_offset = 0;  // the grant's start in a qword
    bool arm = true;
  };
  for (const SlotsCase& slots_case :
       {SlotsCase{.folder = L"lrint_slot_0", .grant_offset = 0}, SlotsCase{.folder = L"lrint_slot_1", .grant_offset = 1},
        SlotsCase{.folder = L"lrint_slot_2", .grant_offset = 2}, SlotsCase{.folder = L"lrint_slot_3", .grant_offset = 3},
        SlotsCase{.folder = L"lrint_slot_4", .grant_offset = 4}, SlotsCase{.folder = L"lrint_slot_5", .grant_offset = 5},
        SlotsCase{.folder = L"lrint_slot_6", .grant_offset = 6}, SlotsCase{.folder = L"lrint_slot_7", .grant_offset = 7},
        SlotsCase{.folder = L"lrint_slot_off", .grant_offset = 1, .arm = false}}) {
    write_ini(true, true);
    if (!slots_case.arm) {
      WritePrivateProfileStringW(INI_SECTION, INI_MATHS_LRINT_ARM, L"0", ini_path.c_str());
    }
    // The requests' sizes as literals: 119 with the arm on, 111 with it off.
    const size_t grant_bytes = (slots_case.arm ? 119 : 111);
    const size_t written_bytes = (slots_case.arm ? 112 : 104);
    const uintptr_t unskipped = next_code() + game_code::LEAD_GAP_BYTES + stubs_bytes;
    // The slots' request (the second of the init) first passes over 8 to 15 bytes: the grant then starts where the
    // case says.
    const size_t skip = sizeof(uintptr_t) + ((slots_case.grant_offset - unskipped) & (sizeof(uintptr_t) - 1));
    const uintptr_t grant = unskipped + skip;
    const uintptr_t expected_slots = (grant + (sizeof(uintptr_t) - 1)) & ~(sizeof(uintptr_t) - 1);
    constexpr size_t SEEN_MARGIN = 8;
    std::memset(at(grant - SEEN_MARGIN), 0xcc, SEEN_MARGIN + grant_bytes + SEEN_MARGIN);
    const size_t used_before = near_code_used;
    skipping_code_calls = 0b10;
    code_skip_bytes = skip;
    const auto [plugin, result] = init_case(slots_case.folder, 0);
    code_skip_bytes = 0;
    const auto [slots, kernels] = maths_placed();
    const uintptr_t lrint_slot = lrint_placed().second;
    const uintptr_t lrint_expected = (slots_case.arm ? (expected_slots + 104) : 0);
    const bool granted = result == 0 && skipping_code_calls == 0 && grant % sizeof(uintptr_t) == slots_case.grant_offset
                         && kernels != 0 && slots == expected_slots && lrint_slot == lrint_expected
                         && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes + skip + grant_bytes
                         && Logged((slots_case.arm ? "slots asked 119 B, granted 13 of 13 forms)"
                                                   : "slots asked 111 B, granted 13 of 13 forms)"));
    Expect(granted, "lrint slot: the first request is 119 bytes with atan2_lrint and its grant holds the thirteen "
                    "other forms' slots at its next 8 bytes and atan2_lrint's right behind them; without atan2_lrint "
                    "the request is the 111 bytes of the thirteen");
    if (!granted) continue;
    bool entries_right = true;
    for (size_t form = 0; form < FORM_COUNT; ++form) {
      if (form == FORM_ATAN2_LRINT && lrint_slot == 0) continue;
      uintptr_t entry = 0;
      std::memcpy(&entry,
                  at((form == FORM_ATAN2_LRINT) ? lrint_slot : (slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[form]))),
                  sizeof(entry));
      entries_right = entries_right && entry == kernels + game_code::MATHS_ENTRIES[form];
    }
    const auto untouched = [&](uintptr_t from, uintptr_t to) {
      return std::all_of(at(from), at(to), [](uint8_t byte) { return byte == 0xcc; });
    };
    Expect(entries_right && untouched(grant - SEEN_MARGIN, slots)
               && untouched(slots + written_bytes, grant + grant_bytes + SEEN_MARGIN),
           "lrint slot: each slot holds its form's kernel, and no byte of the grant but the slots', nor the 8 bytes on "
           "either side of the grant, is written");
    const bool sites_hold =
        lrint_sites_hold(slots_case.arm, [&](const Site&) { return slots_case.arm ? lrint_slot : slots; });
    char lrint_line[128];
    std::snprintf(lrint_line, sizeof(lrint_line), "renodx_attila64: game code: lrint kernel %#zx (347 bytes), slot %#zx",
                  kernels + game_code::LRINT_BASE, lrint_slot);
    Expect(sites_hold && Logged("atan2_lrint off") == !slots_case.arm && logged_line(lrint_line) == slots_case.arm
               && logged_count("renodx_attila64: game code: x87 maths: atan2_lrint off (MathsLrintArm=0), its 10 sites as "
                               "atan2")
                      == (slots_case.arm ? 0 : 1)
               && block_is(kernels, (slots_case.arm ? game_code::KERNEL_BLOCK_LRINT : game_code::KERNEL_BLOCK_PLAIN)),
           "lrint slot: the atan2_lrint sites call through that slot over the int tail, the lrint kernel's line names "
           "it, and the block holds the core's edits; with MathsLrintArm=0 they are atan2 sites, said in one line, on "
           "the block without the edits");
    // A site that calls through another place is not run: those bytes are not a slot of ours.
    if (!sites_hold || !entries_right) continue;
    if (plugin.game_started != nullptr) {
      // Before any run through the sites (a run leaves its exit jumps behind the windows). The game's start looks at
      // atan2_lrint's slot as at the others: no line while it holds its kernel's address;
      // changed, it is said once in the form's word and the row counts as changed.
      plugin.game_started(&api);
      const bool unchanged = plugin.block->rows_changed.load() == 0 && !Logged("x87 maths slot ");
      if (lrint_slot != 0) {
        *at(lrint_slot) ^= 1;
        plugin.game_started(&api);
        *at(lrint_slot) ^= 1;
      }
      Expect(unchanged
                 && logged_count("renodx_attila64: x87 maths slot atan2_lrint changed after we wrote it")
                        == (slots_case.arm ? 1 : 0)
                 && ((plugin.block->rows_changed.load() & GAME_CODE) != 0) == slots_case.arm && !Logged("x87 maths slot atan2 "),
             "lrint slot, game start: the slot unchanged gives no line; changed, it is seen once, in its form's word");
      // The two list append forms' slots are looked at as the others are.
      for (const MathsForm form : {FORM_PB_U16, FORM_PB_PTR}) {
        {
          const std::scoped_lock lock(log_mutex);
          log_lines.clear();
        }
        uint8_t* const slot = at(slots + (game_code::FORM_SLOT[form] * sizeof(uintptr_t)));
        *slot ^= 1;
        plugin.game_started(&api);
        *slot ^= 1;
        Expect(logged_count(std::string("renodx_attila64: x87 maths slot ") + FORM_WORDS[form]
                            + " changed after we wrote it")
                       == 1
                   && !Logged("x87 maths slot atan2"),
               "lrint slot, game start: a list append form's changed slot is seen too, once, in its form's word");
      }
    }
    maths_ready(kernels);
    const WindowRun window = window_run(0, MATHS_FAST[FORM_ATAN2], random_state(), CONTROL_WORD_DEFAULT);
    Expect(CALL_SITES[0].form == FORM_ATAN2_LRINT && window.differs == nullptr && window.path == 'f'
               && maths_latches->used[FORM_ATAN2_LRINT] == (slots_case.arm ? 1 : 0)
               && maths_latches->used[FORM_ATAN2] == (slots_case.arm ? 0 : 1),
           "lrint slot: the first site runs the fast path through its slot and leaves the game's float, int and state");
  }
  // Windows refuses the block's memory, or its execute access (the stand-ins above, in for this one copy's imports):
  // the same state as no room for the slots, with its own line, and no slot taken.
  struct RefusedBlock {
    const wchar_t* folder = nullptr;
    const char* import = nullptr;
    void* stand_in = nullptr;
    const char* line = nullptr;
  };
  for (const RefusedBlock& refused :
       {RefusedBlock{.folder = L"maths_no_memory",
                     .import = "VirtualAlloc",
                     .stand_in = reinterpret_cast<void*>(NoKernelsAlloc),
                     .line = "renodx_attila64: game code: x87 maths: no memory for its kernels (error 8), its sites "
                             "checked only"},
        RefusedBlock{.folder = L"maths_not_executable",
                     .import = "VirtualProtect",
                     .stand_in = reinterpret_cast<void*>(NoKernelsProtect),
                     .line = "renodx_attila64: game code: x87 maths: its kernels not made executable (error 5), its "
                             "sites checked only"}}) {
    write_ini(true, true);
    const size_t used_before = near_code_used;
    swapped_import = refused.import;
    import_stand_in = refused.stand_in;
    const auto [plugin, result] = init_case(refused.folder, 0);
    Expect(result == 0 && swapped_import == nullptr && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
               && logged_line(refused.line)
               && std::ranges::all_of(CALL_SITES,
                                      [&](const CallSite& call) {
                                        return logged_line(site_line(SITES[call.label], "checked (check only)"))
                                               && holds_game_bytes(SITES[call.label]);
                                      })
               && logged_line(site_line(SITES[CODE_PATCHES[0].label], "applied")) && !Logged("x87 maths slots 0x")
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes,
           "maths: without memory for the block, or without execute access to it, the call sites are checked only, "
           "said in one line, and no slot is taken");
  }
  // The loader's page with room for fewer slots than forms: the request steps down one form at a time from the last
  // (the first request, then every other form's slots, then one fewer each time, refused; the next request granted), so a
  // later form's slot never costs an earlier form its own. One case per grant, down to the maths forms alone: the
  // forms with a slot have their sites written, the forms behind them only checked, with no kernel line of their
  // own, and the row is in. Only the slots asked for are written, and looked at again at the game's start: the 8
  // bytes behind them in the loader's page are as they were.
  // The requests' sizes are literals here: 119 for the first, then 7 + 8 a form from the 13 other forms down, the
  // same with atan2_lrint as without it. The append kernels' line names each grant: a 0 for the place of a form
  // without a slot (the pointer list's first, then the 16-bit list's, then the entry copy's with the line itself), and
  // so does the store-forward kernels' line (the three line-of-sight multiplies' from the last, the first grants that
  // drop H3, then H2, then H1; then the 16-byte copy's with the line itself).
  static_assert(game_code::SLOT_FORM_COUNT == 13,
                "the step cases' 111 and \"13 of 13\" are for 13 other slot forms");
  constexpr std::array<size_t, 10> STEP_BYTES = {111, 103, 95, 87, 79, 71, 63, 55, 47, 39};
  static_assert(STEP_BYTES.size() == game_code::SLOT_FORM_COUNT - FORM_MATHS_COUNT + 1 && MATHS_SLOTS_BYTES == 119);
  for (size_t granted_forms = game_code::SLOT_FORM_COUNT - 1; granted_forms >= FORM_MATHS_COUNT; --granted_forms) {
    write_ini(true, true);
    const uintptr_t memory = next_code();
    // The loader's page from here on, as far as this init can reach.
    const size_t page_seen = game_code::LEAD_GAP_BYTES + stubs_bytes + (2 * game_code::BLOCK_ALIGNMENT);
    const std::vector<uint8_t> page_before(at(memory), at(memory + page_seen));
    const size_t used_before = near_code_used;
    // The stubs' request granted, then the first request and one request per form count above the grant refused.
    failing_code_calls = ((uint32_t{1} << (game_code::SLOT_FORM_COUNT - granted_forms + 1)) - 1) << 1;
    const auto [plugin, result] = init_case((L"maths_slots_" + std::to_wstring(granted_forms)).c_str(), 0);
    const auto [slots, kernels] = maths_placed();
    const size_t granted_bytes = granted_forms * sizeof(uintptr_t);
    const bool granted = result == 0 && failing_code_calls == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                         && kernels != 0 && slots >= memory
                         && slots + granted_bytes + sizeof(uintptr_t) <= memory + page_seen
                         && near_code_used - used_before
                                == game_code::LEAD_GAP_BYTES + stubs_bytes
                                       + STEP_BYTES[game_code::SLOT_FORM_COUNT - granted_forms];
    Expect(granted, "maths: with room for some forms' slots only, those are taken and nothing more");
    char append_line[192];
    std::snprintf(append_line, sizeof(append_line),
                  "renodx_attila64: game code: push_back kernels %#zx %#zx %#zx (53, 51, 42 bytes; slots asked %zu B, "
                  "granted %zu of 13 forms)",
                  ((game_code::FORM_SLOT[FORM_PB_U16] < granted_forms) ? (kernels + game_code::PB_U16_ENTRY) : 0),
                  ((game_code::FORM_SLOT[FORM_PB_PTR] < granted_forms) ? (kernels + game_code::PB_PTR_ENTRY) : 0),
                  kernels + game_code::PB_ENT_ENTRY, STEP_BYTES[game_code::SLOT_FORM_COUNT - granted_forms],
                  granted_forms);
    Expect(std::ranges::all_of(CALL_SITES,
                               [&](const CallSite& call) {
                                 const Site& site = SITES[call.label];
                                 // An atan2_lrint site: written as plain atan2, through atan2's slot.
                                 if (game_code::FORM_SLOT[as_atan2(call.form)] < granted_forms) {
                                   return logged_line(site_line(site, "applied")) && !holds_game_bytes(site);
                                 }
                                 return logged_line(site_line(site, "checked (check only)")) && holds_game_bytes(site);
                               })
               && Logged("sort result kernel") == (FORM_SORT_RESULT < granted_forms)
               && Logged("push_back kernels") == (FORM_PB_ENT < granted_forms)
               && (FORM_PB_ENT >= granted_forms || logged_line(append_line))
               && Logged("stlf kernels") == (FORM_STLF_34F37F6 < granted_forms)
               && (FORM_STLF_34F37F6 >= granted_forms || logged_line(stlf_kernels_line(kernels, granted_forms)))
               && !Logged("stlf sse4.1 forms")
               && Logged("sort entry kernel") == (FORM_SORT_ENTRY < granted_forms) && Logged("x87 maths slots 0x")
               && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1,
           "maths: the forms with a slot have their sites written, the forms behind them only checked, with no "
           "kernel line (the append kernels' and the store-forward kernels' lines a 0 in their place), every group "
           "in");
    if (granted) {
      Expect(std::equal(at(slots + granted_bytes), at(slots + granted_bytes + sizeof(uintptr_t)),
                        page_before.begin() + static_cast<ptrdiff_t>(slots + granted_bytes - memory)),
             "maths: the bytes behind the granted slots are not written");
      maths_ready(kernels);
      const WindowRun window = window_run(0, MATHS_FAST[as_atan2(CALL_SITES[0].form)], random_state(), CONTROL_WORD_DEFAULT);
      Expect(window.differs == nullptr && window.path == 'f', "maths: a site through such slots runs the fast path");
      if (plugin.game_started != nullptr) {
        plugin.game_started(&api);
        Expect(plugin.block->rows_changed.load() == 0 && !Logged("changed after we wrote it")
                   && !Logged("changed after we patched it"),
               "maths, game start: only the granted slots are looked at again");
      }
    }
  }
  {
    // No room for the slots at all (every request refused, down to the maths forms' alone): no call site is written,
    // they are only checked, the row stays in with its stubs and its rewrites in place, which need no slot.
    write_ini(true, true);
    const size_t used_before = near_code_used;
    failing_code_calls = ((uint32_t{1} << (game_code::SLOT_FORM_COUNT - FORM_MATHS_COUNT + 2)) - 1) << 1;
    const auto [plugin, result] = init_case(L"maths_no_slots", 0);
    Expect(result == 0 && failing_code_calls == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
               && logged_line("renodx_attila64: game code: x87 maths: no code near the game for its slots ("
                              + std::to_string((sizeof(uintptr_t) - 1) + (FORM_MATHS_COUNT * sizeof(uintptr_t)))
                              + " bytes asked), its sites checked only")
               && std::ranges::all_of(CALL_SITES,
                                      [&](const CallSite& call) {
                                        return logged_line(site_line(SITES[call.label], "checked (check only)"));
                                      })
               && std::ranges::all_of(CALL_SITES,
                                      [&](const CallSite& call) { return holds_game_bytes(SITES[call.label]); })
               && std::ranges::all_of(CODE_PATCHES,
                                      [&](const CodePatch& patch) {
                                        return logged_line(site_line(SITES[patch.label], "applied"))
                                               && !holds_game_bytes(SITES[patch.label]);
                                      })
               && !Logged("x87 maths slots 0x") && logged_line(site_line(ROWS_SITE, "applied"))
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes
               && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1,
           "maths: no code near the game for the slots leaves the call sites checked only, said in one line, the row, "
           "every group and its rewrites in place in");
    if (plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0
                 && logged_line(started_line(code_sites - CALL_SITES.size())),
             "maths, game start: sites that were only checked are not counted as written");
    }
  }
  // The loader's patch calls of an init with only this row: the sprite rows' jump, the rewrites in place, then the call
  // sites in the table's order. A refused site takes its group out and no other (R-1596): the group's written sites
  // come out again in the table's order backwards, the other groups go on.
  constexpr const char* WITHDRAWN = "withdrawn (a later site of its group failed)";
  constexpr const char* DROPPED = "check dropped (a site of its group failed)";
  constexpr uint32_t FIRST_CALL_SITE = 1 + CODE_PATCHES.size();
  // The cell copy's two rewrites: the second drops the game's null check, which the first repeats, so the second is
  // never in the image without the first. The check site behind them is of their group.
  const Site& cell_first = SITES[LABEL_CELL_COPY_3064CFB];
  const Site& cell_second = SITES[LABEL_CELL_COPY_3064D08];
  const auto cell_patch_call = static_cast<uint32_t>(
      1 + (std::ranges::find(CODE_PATCHES, LABEL_CELL_COPY_3064CFB, &CodePatch::label) - CODE_PATCHES.begin()));
  static_assert(std::ranges::find(CODE_PATCHES, LABEL_CELL_COPY_3064CFB, &CodePatch::label) + 1
                == std::ranges::find(CODE_PATCHES, LABEL_CELL_COPY_3064D08, &CodePatch::label));
  // Whether the kernels' block an init placed (its slots lie behind the stubs) still stands: committed code. A block
  // that was given back is free memory or, by now, someone else's data (Windows hands a freed address out again: the
  // blocks sit at the top of the process's allocations, where its next one lands; which one was not traced): never
  // memory that can be run.
  const auto kernels_stand = [&](uintptr_t memory) {
    uintptr_t entry = 0;
    std::memcpy(&entry, at(slots_at(memory)), sizeof(entry));
    MEMORY_BASIC_INFORMATION pages = {};
    VirtualQuery(at(entry - game_code::MATHS_ENTRIES[0]), &pages, sizeof(pages));
    return pages.State == MEM_COMMIT && pages.Protect == PAGE_EXECUTE_READ;
  };
  // An init that leaves the cell group out, its sites with `first_words` / `second_words` and the check site
  // dropped: the sprite group and every call group are in (`call_words`), `near_code` bytes of code memory taken.
  const auto cell_group_out = [&](const wchar_t* folder, uint32_t patch_mask, uint32_t code_mask,
                                  const char* first_words, const char* second_words, const char* call_words,
                                  size_t near_code) {
    write_ini(true, true);
    failing_patch_calls = patch_mask;
    failing_code_calls = code_mask;
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(folder, 0);
    return failing_patch_calls == 0 && failing_code_calls == 0
           && groups_in(plugin, result, 1, cell_first, REFUSAL_WRITE_FAILED)
           && row_sites_are("applied", call_words,
                            [&](const Site& site) -> const char* {
                              if (site.label == LABEL_CELL_COPY_3064CFB) return first_words;
                              if (site.label == LABEL_CELL_COPY_3064D08) return second_words;
                              return (site.label == LABEL_CELL_JMP_3064D14) ? DROPPED : nullptr;
                            })
           && near_code_used - used_before == near_code;
  };
  constexpr size_t ROW_NEAR_CODE = game_code::LEAD_GAP_BYTES + stubs_bytes + MATHS_SLOTS_BYTES;
  // G-6: the loader refuses the second rewrite: the first holds the game's bytes again.
  Expect(cell_group_out(L"maths_rewrite_refused", 1U << (cell_patch_call + 1), 0, WITHDRAWN, "skipped (WRITE_FAILED)", "applied", ROW_NEAR_CODE),
         "group: the second rewrite refused by the loader takes the cell group out, the first withdrawn and the check "
         "site dropped; the sprite group and every call site stay in");
  // G-7: the loader refuses the first: the second is not tried.
  Expect(cell_group_out(L"cell_first_refused", 1U << cell_patch_call, 0, "skipped (WRITE_FAILED)", "skipped (GROUP)", "applied", ROW_NEAR_CODE),
         "group: the first rewrite refused by the loader leaves the second untried in its group's words; the rest "
         "is in");
  // G-8: the loader refuses the second, and then cannot put the first one's bytes back. No slots (every request for
  // them refused, down to the maths forms' alone), so no call site's patch call lies between the two; the rewrites in place
  // behind the cell copy in the table (their groups go on) are written in between, one patch call each. The first
  // stays ours and says so, the second is the game's.
  const auto rewrites_behind_cell = static_cast<uint32_t>(
      &CODE_PATCHES.back() - &*std::ranges::find(CODE_PATCHES, LABEL_CELL_COPY_3064D08, &CodePatch::label));
  Expect(cell_group_out(L"cell_first_left",
                        (1U << (cell_patch_call + 1)) | (1U << (cell_patch_call + 2 + rewrites_behind_cell)),
                        ((uint32_t{1} << (game_code::SLOT_FORM_COUNT - FORM_MATHS_COUNT + 2)) - 1) << 1,
                        "its bytes could not be put back", "skipped (WRITE_FAILED)",
                        "checked (check only)", game_code::LEAD_GAP_BYTES + stubs_bytes)
             && std::memcmp(at(cell_first.address),
                            std::ranges::find(CODE_PATCHES, LABEL_CELL_COPY_3064CFB, &CodePatch::label)->bytes.data(),
                            cell_first.length)
                    == 0
             && holds_game_bytes(cell_second),
         "group: a first rewrite whose bytes cannot be put back is named and stays written, alone: the game's code "
         "with the check done twice");
  // Retired with R-1596, their code paths kept (the first row of the table that can reach them brings a case back):
  // - cell_second_left (a refused call site, then the second rewrite's put-back refused: the first is `kept`). A
  //   call site's refusal no longer touches the cell group, and inside the group the second is never written once a
  //   site of it was refused, so no start of this table leaves the second ours with its group out.
  // - maths_site_left (a refused call site, then an earlier call site's put-back refused). A call site is a group of
  //   its own: nothing of it was written before its refusal, so it has nothing to put back.

  // An init that leaves one call site's group out, `site`'s with `refusal` (`changed`: the byte changed before the
  // init, and back after it; 0: none): the site says so once and is the game's, every other group is in, the kernels
  // and their slots are placed and stay. The copy (moved out: the caller still calls it), and whether all of that held.
  const auto call_group_out = [&](const wchar_t* folder, uint32_t patch_mask, uint32_t code_mask, uintptr_t changed,
                                  const Site& site, Refusal refusal) {
    write_ini(true, true);
    failing_patch_calls = patch_mask;
    failing_code_calls = code_mask;
    const uintptr_t memory = next_code();
    const size_t used_before = near_code_used;
    CaseCopy copy = init_case(folder, changed);
    if (changed != 0) {
      *at(changed) ^= 1;
    }
    const std::string skipped = std::string("skipped (") + REFUSAL_WORDS[refusal] + ")";
    const bool out_alone = failing_patch_calls == 0 && groups_in(copy.plugin, copy.result, 1, site, refusal)
                           && row_sites_are("applied", "applied",
                                            [&](const Site& other) -> const char* {
                                              return (other.label == site.label) ? skipped.c_str() : nullptr;
                                            })
                           && Logged("x87 maths slots 0x") && kernels_stand(memory)
                           && near_code_used - used_before == ROW_NEAR_CODE;
    return std::pair{std::move(copy), out_alone};
  };
  {
    // G-2: a byte of a call site's held game code right behind its own bytes (its compare window covers it).
    const auto [copy, out_alone] = call_group_out(
        L"group_call_held", 0, 0, GROUP_CALL_SITE.address + GROUP_CALL_SITE.length, GROUP_CALL_SITE, REFUSAL_NEIGHBOUR);
    Expect(out_alone, "group: a changed byte of a call site's held code refuses that site alone; every other call "
                      "site is applied, the kernels placed");
    if (out_alone && copy.plugin.game_started != nullptr) {
      const auto started_with = [&](uintptr_t changed) {
        {
          const std::scoped_lock lock(log_mutex);
          log_lines.clear();
        }
        *at(changed) ^= 1;
        copy.plugin.game_started(&api);
        *at(changed) ^= 1;
        return copy.plugin.block->rows_changed.load();
      };
      // G-13 c, then b (the changed word stays set).
      Expect(started_with(GROUP_CALL_RANGE.hi - 1) == 0 && !Logged("changed after we patched it"),
             "group, game start: the held code of a group that is out is not looked at");
      Expect(started_with(GROUP_CALL_NEXT_RANGE.hi - 1) == GAME_CODE && logged_line(changed_line(GROUP_CALL_NEXT))
                 && !logged_line(changed_line(GROUP_CALL_SITE)),
             "group, game start: the held code of a written call site is, in that site's words");
    }
  }
  // G-2b: the last byte of a held range that ends behind its site's compare window.
  Expect(call_group_out(L"group_call_held_only", 0, 0, HELD_ONLY_RANGE.hi - 1, HELD_ONLY_SITE, REFUSAL_HELD).second,
         "group: a changed byte of a call site's held code behind its compare window refuses that site alone, as "
         "held code");
  {
    // The last byte of an atan2_lrint site's int tail, which its held range covers: that site alone is out, as held
    // code; the other nine and every other call site are applied, in lrint mode.
    const HeldRange& tail_range = *std::ranges::find(HELD_RANGES, LABEL_X87_ATAN2_846F6F, &HeldRange::label);
    const Site& tail_site = SITES[LABEL_X87_ATAN2_846F6F];
    Expect(CALL_SITES[0].label == LABEL_X87_ATAN2_846F6F && tail_range.hi == CALL_SITES[0].window_end
               && tail_range.hi - 1 >= tail_site.address + tail_site.length + SITE_MARGIN
               && call_group_out(L"group_lrint_tail", 0, 0, tail_range.hi - 1, tail_site, REFUSAL_HELD).second
               && lrint_placed().second != 0,
           "group: a changed byte of an atan2_lrint site's int tail refuses that site alone, as held code; the "
           "other sites of the form keep their slot");
  }
  {
    // A list append entry (a jump entry form's site): its own first byte changed refuses it alone, as any call
    // site's. Its held code is its whole function, which its kernel stands in for: a byte of the function far behind
    // the entry's compare window, and the function's last byte, refuse that entry alone as held code.
    const Site& entry_u16 = SITES[LABEL_PB_ENTRY_6B7F50];
    const Site& entry_ptr = SITES[LABEL_PB_ENTRY_6877B0];
    constexpr uintptr_t FAR_BEHIND = 0x6b7f69;
    Expect(call_group_out(L"group_entry_differs", 0, 0, entry_u16.address, entry_u16, REFUSAL_DIFFERS).second
               && FAR_BEHIND >= entry_u16.address + entry_u16.length + SITE_MARGIN
               && call_group_out(L"group_entry_held", 0, 0, FAR_BEHIND, entry_u16, REFUSAL_HELD).second
               && call_group_out(L"group_entry_held_end", 0, 0,
                                 std::ranges::find(HELD_RANGES, LABEL_PB_ENTRY_6877B0, &HeldRange::label)->hi - 1, entry_ptr,
                                 REFUSAL_HELD)
                      .second,
           "group: a list append entry with other bytes, or with a changed byte anywhere in its function, is out "
           "alone; every other call site is applied");
  }
  // G-3: a call site's own first byte.
  Expect(call_group_out(L"group_call_differs", 0, 0, GROUP_CALL_SITE.address, GROUP_CALL_SITE, REFUSAL_DIFFERS).second,
         "group: a call site with other bytes says so once and is out alone");
  // G-4: a byte of the margin in front of a call site, in no held range.
  Expect(call_group_out(L"group_call_margin", 0, 0, GROUP_CALL_MARGIN_BYTE, GROUP_CALL_SITE, REFUSAL_NEIGHBOUR).second,
         "group: a changed byte in front of a call site refuses that site alone");
  {
    // G-5: the loader refuses the third call site: the two before it and every one behind it are applied, and the
    // kernels they call stay.
    const auto [copy, out_alone] = call_group_out(L"maths_site_refused", 1U << (FIRST_CALL_SITE + GROUP_CALL), 0, 0,
                                                  GROUP_CALL_SITE, REFUSAL_WRITE_FAILED);
    Expect(out_alone, "group: a call site the loader refuses is out alone; the call sites behind it are still "
                      "written and the block stays");
    if (out_alone) {
      maths_ready(maths_placed().second);
      const WindowRun window = window_run(0, MATHS_FAST[as_atan2(CALL_SITES[0].form)], random_state(), CONTROL_WORD_DEFAULT);
      Expect(window.differs == nullptr && window.path == 'f',
             "group: a call site written before the refused one still runs its kernel");
    }
  }
  // G-9: the loader refuses every patch: every written group is out and the row with them. With the list sort's
  // own key 0 its windows are only checked: their groups stay in on the groups' line and hold no row (nothing of the
  // row is written); with the key 1 they are written, and so refused too. The half's line is from before the sprite
  // rows' refusal and stays; the kernels, which no site calls, are given back.
  for (const bool sort_on : {false, true}) {
    sort_ini(true, (sort_on ? L"1" : L"0"));
    const uintptr_t memory = next_code();
    const size_t used_before = near_code_used;
    refused_patch = [](uintptr_t) { return true; };
    const auto [plugin, result] = init_case((sort_on ? L"group_all_out_sort" : L"group_all_out"), 0);
    refused_patch = nullptr;
    const size_t checked_in = (sort_on ? 0 : list_sort::WINDOW_COUNT) + KEYED_STUBS;
    Expect(result == 0 && rows_are(plugin, 0, GAME_CODE, GAME_CODE) && Logged("sprites off, game code off")
               && logged_count(groups_line(checked_in, &*std::ranges::find(SITES, uint8_t{ROW_GAME_CODE}, &Site::row),
                                           REFUSAL_WRITE_FAILED))
                      == 1
               && row_sites_are("skipped (WRITE_FAILED)", "skipped (WRITE_FAILED)",
                                [sort_on](const Site& site) -> const char* {
                                  // a rewrite behind its group's first: the cell copy's second, the element copy's
                                  if (site.kind == SITE_PATCH && site.group != site.label) return "skipped (GROUP)";
                                  if (site.kind == SITE_SLOT_CALL && sort_on) return "skipped (WRITE_FAILED)";
                                  return (site.label == LABEL_CELL_JMP_3064D14) ? DROPPED : nullptr;
                                })
               && logged_count("renodx_attila64: scenery sort: 0 of " + std::to_string(list_sort::WINDOW_COUNT)
                               + " windows")
                      == (sort_on ? 1 : 0)
               && !Logged("game code stubs") && !Logged("x87 maths slots 0x") && !Logged(": withdrawn (")
               && near_code_used - used_before == ROW_NEAR_CODE,
           "group: with every patch refused every written group is out, each site in its own words, and the row is "
           "off: windows and stubs' sites that were only checked do not keep it on");
    const auto line_at = [](const std::string& line) {
      const std::shared_lock lock(log_mutex);
      return std::ranges::find(log_lines, line) - log_lines.begin();
    };
    Expect(line_at(site_line(HALF_SITE, "checked (check only)"))
               < line_at(site_line(ROWS_SITE, "skipped (WRITE_FAILED)")),
           "group: the half's line stands in front of the sprite rows' refusal");
    Expect(!kernels_stand(memory), "group: with no call site in the block is given back");
  }
  {
    // G-9c: the list sort's key on, and the loader refuses every patch but the windows': the written windows are the
    // only groups in, and they hold the row.
    sort_ini(true, L"1");
    refused_patch = [](uintptr_t at) {
      return std::ranges::none_of(list_sort::WINDOW_LABELS, [at](SiteLabel label) { return SITES[label].address == at; });
    };
    const auto [plugin, result] = init_case(L"group_windows_alone", 0);
    refused_patch = nullptr;
    Expect(groups_in(plugin, result, GROUP_COUNT - list_sort::WINDOW_COUNT - KEYED_STUBS,
                     *std::ranges::find(SITES, uint8_t{ROW_GAME_CODE}, &Site::row), REFUSAL_WRITE_FAILED)
               && row_sites_are("skipped (WRITE_FAILED)", "skipped (WRITE_FAILED)",
                                [](const Site& site) -> const char* {
                                  // a rewrite behind its group's first: the cell copy's second, the element copy's
                                  if (site.kind == SITE_PATCH && site.group != site.label) return "skipped (GROUP)";
                                  if (site.kind == SITE_SLOT_CALL) return "applied";
                                  return (site.label == LABEL_CELL_JMP_3064D14) ? DROPPED : nullptr;
                                })
               && logged_count("renodx_attila64: scenery sort: " + std::to_string(list_sort::WINDOW_COUNT) + " of "
                               + std::to_string(list_sort::WINDOW_COUNT) + " windows")
                      == 1,
           "group: with every patch but the list sort's windows refused the written windows alone keep the row on");
  }
  // G-9d: the loader refuses every patch while some groups are only checked: the pair rewrites (StlfPairArm 0), the
  // SSE4.1 forms' call sites (StlfSse41Arm 0, and 2 for a CPU without it), every call site (no memory for the kernels).
  // Those groups are in on the groups' line, but nothing of the row is written: the row is off and no later step runs.
  struct CheckedOnly {
    const wchar_t* folder = nullptr;
    const wchar_t* key = nullptr;
    const wchar_t* value = nullptr;
    bool (*is_checked)(const Site& site) = nullptr;
  };
  const auto sse41_site = [](const Site& site) {
    return std::ranges::any_of(CALL_SITES, [&site](const CallSite& call) {
      return call.label == site.label && call.form != FORM_ATAN2_LRINT
             && game_code::FORM_SLOT[call.form] >= game_code::SLOT_FORM_COUNT - game_code::STLF_SSE41_FORMS;
    });
  };
  for (const CheckedOnly& only : std::initializer_list<CheckedOnly>{
           {.folder = L"group_all_out_pair_0",
            .key = INI_STLF_PAIR_ARM,
            .value = L"0",
            .is_checked =
                [](const Site& site) {
                  return site.label == LABEL_STLF_3004F8B || site.label == LABEL_STLF_3020033
                         || site.label == LABEL_STLF_AC356A;
                }},
           {.folder = L"group_all_out_sse41_0", .key = INI_STLF_SSE41_ARM, .value = L"0", .is_checked = sse41_site},
           {.folder = L"group_all_out_sse41_2", .key = INI_STLF_SSE41_ARM, .value = L"2", .is_checked = sse41_site},
           {.folder = L"group_all_out_no_memory",
            .is_checked = [](const Site& site) { return site.kind == SITE_CALL; }}}) {
    write_ini(true, true);
    if (only.key != nullptr) {
      WritePrivateProfileStringW(INI_SECTION, only.key, only.value, ini_path.c_str());
    } else {
      swapped_import = "VirtualAlloc";
      import_stand_in = reinterpret_cast<void*>(NoKernelsAlloc);
    }
    refused_patch = [](uintptr_t) { return true; };
    const auto [plugin, result] = init_case(only.folder, 0);
    refused_patch = nullptr;
    const auto checked_groups = static_cast<size_t>(std::ranges::count_if(SITES, only.is_checked));
    Expect(result == 0 && swapped_import == nullptr && checked_groups != 0 && rows_are(plugin, 0, GAME_CODE, GAME_CODE)
               && Logged("sprites off, game code off")
               && logged_count(groups_line(list_sort::WINDOW_COUNT + KEYED_STUBS + checked_groups,
                                           &*std::ranges::find(SITES, uint8_t{ROW_GAME_CODE}, &Site::row),
                                           REFUSAL_WRITE_FAILED))
                      == 1
               && std::ranges::all_of(SITES,
                                      [&](const Site& site) {
                                        if (site.row != ROW_GAME_CODE) return true;
                                        if (!holds_game_bytes(site)) return false;
                                        if (only.is_checked(site)) {
                                          return logged_count(site_line(site, "checked (check only)")) == 1;
                                        }
                                        return site.kind != SITE_CHECK || !only.is_checked(SITES[site.group])
                                               || logged_count(site_line(site, "check dropped (a site of its row "
                                                                               "failed)"))
                                                      == 1;
                                      })
               && !Logged("game code: sqrt sites"),
           "group: with every patch refused, groups that are only checked (a test arm, no SSE4.1, no memory for the "
           "kernels) do not keep the row on");
  }
  {
    // G-9b: the loader refuses every call site and nothing else: the sprite and cell groups are in and the row with
    // them, and the kernels, which no site calls, are given back all the same.
    write_ini(true, true);
    const uintptr_t memory = next_code();
    const size_t used_before = near_code_used;
    refused_patch = [](uintptr_t at) {
      return std::ranges::any_of(CALL_SITES, [at](const CallSite& call) { return SITES[call.label].address == at; });
    };
    const auto [plugin, result] = init_case(L"group_calls_out", 0);
    refused_patch = nullptr;
    Expect(groups_in(plugin, result, CALL_SITES.size(),
                     SITES[std::ranges::min(CALL_SITES, {}, &CallSite::label).label], REFUSAL_WRITE_FAILED)
               && row_sites_are("applied", "skipped (WRITE_FAILED)", no_site_out)
               && logged_line(stubs_line(stubs_at(memory, game_code::LEAD_GAP_BYTES)))
               && !Logged("x87 maths slots 0x") && near_code_used - used_before == ROW_NEAR_CODE,
           "group: with every call site refused the sprite and cell groups are in, and the row");
    Expect(!kernels_stand(memory),
           "group: with every call group out and the row in the block is given back");
    if (plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Expect(!Logged("x87 maths slot "),
             "group, game start: with the block given back no slot is looked at, atan2_lrint's neither");
    }
  }

  // The store-forward rows at the install step (STLF_ROWS). They are rewrites in place of the game code row, written
  // before every call site, and the rows' sites come last in the table. Each row and the check site behind it are a
  // group: a refusal takes out that group alone, and nothing of it is written.
  std::printf("  the store-forward rows: the install step\n");
  // Every window holds our bytes or the game's (`other`'s the other of the two), the byte in front of it and the
  // check site behind it the game's.
  const auto stlf_windows_hold = [&](bool ours, SiteLabel other = LABEL_COUNT) {
    return std::ranges::all_of(STLF_ROWS, [&](const StlfRow& row) {
      const std::array<uint8_t, 12>& held = ((ours != (row.label == other)) ? row.ours : row.game);
      return std::memcmp(at(row.address), held.data(), row.length) == 0
             && *at(row.address - 1) == SITES[row.label].window[SITE_MARGIN - 1]
             && std::memcmp(at(row.address + row.length), row.closer_game.data(), row.closer_length) == 0;
    });
  };
  const auto stlf_lines = [&](const char* window_words, const char* closer_words) {
    return std::ranges::all_of(STLF_ROWS, [&](const StlfRow& row) {
      return (window_words == nullptr || logged_count(site_line(SITES[row.label], window_words)) == 1)
             && logged_count(site_line(SITES[row.closer], closer_words)) == 1;
    });
  };
  // The element copy's four windows (COPY_ROWS): each holds our bytes (its bit of `ours`, the first row's the lowest)
  // or the game's; the byte in front of the first and the check site behind the last are the game's.
  constexpr uint32_t COPY_ALL = (1U << COPY_ROWS.size()) - 1;
  const auto copy_windows_hold = [&](uint32_t ours) {
    const StlfRow& last = COPY_ROWS.back();
    bool hold = *at(COPY_ROWS[0].address - 1) == SITES[COPY_ROWS[0].label].window[SITE_MARGIN - 1]
                && std::memcmp(at(last.address + last.length), last.closer_game.data(), last.closer_length) == 0;
    for (size_t index = 0; index < COPY_ROWS.size(); ++index) {
      const StlfRow& row = COPY_ROWS[index];
      const std::array<uint8_t, 12>& held = ((((ours >> index) & 1) != 0) ? row.ours : row.game);
      hold = hold && std::memcmp(at(row.address), held.data(), row.length) == 0;
    }
    return hold;
  };
  const Site& copy_lead = SITES[COPY_ROWS[0].label];
  // The loader's patch call that writes the element copy's first site (the sprite rows' jump is the first call).
  const auto copy_patch_call = static_cast<uint32_t>(
      1 + (std::ranges::find(CODE_PATCHES, COPY_ROWS[0].label, &CodePatch::label) - CODE_PATCHES.begin()));
  // The 16-byte copy's call site.
  const Site& copy16_site = SITES[LABEL_STLF_34F37F6];
  {
    // All in, with no value key in the ini: its default writes them.
    write_ini(true, true);
    const auto [plugin, result] = init_case(L"stlf_all_in", 0);
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && stlf_windows_hold(true)
               && stlf_lines("applied", "applied (game's bytes kept)") && !Logged("(DIFFERS)")
               && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1 && !Logged("first out"),
           "store-forward: all in by default, each window ours to its last byte and no further, each row's line");
    {
      // The element copy's four windows and the 16-byte copy's call site: the call through its form's own slot,
      // which holds its kernel, then the nop; the byte behind it is the game's.
      const auto [slots, kernels] = maths_placed();
      std::array<uint8_t, 7> written = {0xff, 0x15, 0, 0, 0, 0, 0x90};
      const auto displacement = static_cast<int32_t>(slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[FORM_STLF_34F37F6])
                                                     - (uintptr_t{copy16_site.address} + game_code::CALL_SITE_SLOT_END));
      std::memcpy(written.data() + 2, &displacement, sizeof(displacement));
      uintptr_t entry = 0;
      std::memcpy(&entry, at(slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[FORM_STLF_34F37F6])), sizeof(entry));
      Expect(copy_windows_hold(COPY_ALL) && row_sites_are("applied", "applied", no_site_out) && kernels != 0
                 && copy16_site.length == written.size()
                 && std::memcmp(at(copy16_site.address), written.data(), written.size()) == 0
                 && *at(copy16_site.address + copy16_site.length)
                        == copy16_site.window[SITE_MARGIN + copy16_site.length]
                 && entry == kernels + game_code::STLF_34F37F6_ENTRY
                 && std::memcmp(at(entry), game_code::STLF_34F37F6_KERNEL.data(),
                                game_code::STLF_34F37F6_KERNEL.size())
                        == 0
                 && logged_count(stlf_kernels_line(kernels, game_code::SLOT_FORM_COUNT)) == 1,
             "store-forward: the element copy's four windows are ours and no byte around them; the 16-byte copy's "
             "site is the call through its own slot and the nop, its kernel's line names the kernel");
    }
    if (plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0 && !Logged("changed after we patched it"),
             "store-forward, game start: unchanged windows give no line");
      for (const uintptr_t address :
           {uintptr_t{STLF_ROWS[0].address} + STLF_ROWS[0].length - 1, uintptr_t{STLF_ROWS[4].address},
            uintptr_t{STLF_ROWS[3].address} + 12, uintptr_t{COPY_ROWS[1].address} + 4,
            uintptr_t{COPY_ROWS[3].address} + COPY_ROWS[3].length,
            uintptr_t{copy16_site.address} + game_code::CALL_SITE_SLOT_END}) {
        {
          const std::scoped_lock lock(log_mutex);
          log_lines.clear();
        }
        *at(address) ^= 1;
        plugin.game_started(&api);
        *at(address) ^= 1;
        const auto changed = std::ranges::find_if(SITES, [address](const Site& site) {
          return site.row == ROW_GAME_CODE && site.address <= address && address < site.address + site.length;
        });
        Expect((plugin.block->rows_changed.load() & GAME_CODE) != 0 && logged_count(changed_line(*changed)) == 1,
               "store-forward, game start: a changed byte of a window, of a check site or of the 16-byte copy's "
               "nop is seen in its site's words");
      }
    }
  }
  {
    // StlfPairArm 0 (a test key of [Attila64Plugin]): the three pair rewrites are only checked and hold the game's
    // bytes, their groups in, with the arm's one line; the thunks, the element copy and every call site are written as
    // with no key, and the slots and the code near the game asked for are the same (at this tip the first request,
    // 119 bytes, for every form's slots: the pair rewrites need none).
    write_ini(true, true);
    WritePrivateProfileStringW(INI_SECTION, INI_STLF_PAIR_ARM, L"0", ini_path.c_str());
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(L"stlf_pair_arm_0", 0);
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
               && logged_count("renodx_attila64: game code: stlf pair forms: StlfPairArm 0, their sites checked only")
                      == 1
               && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1
               && row_sites_are("applied", "applied",
                                [](const Site& site) -> const char* {
                                  if (site.label == LABEL_STLF_3004F8B || site.label == LABEL_STLF_3020033
                                      || site.label == LABEL_STLF_AC356A) {
                                    return "checked (check only)";
                                  }
                                  return nullptr;
                                })
               && std::ranges::all_of(std::span(STLF_ROWS).first(3),
                                      [&](const StlfRow& row) {
                                        return std::memcmp(at(row.address), row.game.data(), row.length) == 0;
                                      })
               && copy_windows_hold(COPY_ALL) && Logged("stlf kernels")
               && Logged(("slots asked 119 B, granted " + std::to_string(game_code::SLOT_FORM_COUNT) + " of "
                          + std::to_string(game_code::SLOT_FORM_COUNT)
                          + " forms")
                             .c_str())
               && near_code_used - used_before == ROW_NEAR_CODE,
           "store-forward, StlfPairArm 0: the three pair rewrites checked only with the game's bytes and one line, "
           "every other site written, the same slots and code near the game");
  }
  {
    // With Faster Game CPU Code 0 every site is only checked: StlfPairArm 0 and StlfSse41Arm 0 then say nothing.
    write_ini(true, false);
    WritePrivateProfileStringW(INI_SECTION, INI_STLF_PAIR_ARM, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_SECTION, INI_STLF_SSE41_ARM, L"0", ini_path.c_str());
    const auto [plugin, result] = init_case(L"stlf_pair_arm_0_value_0", 0);
    Expect(result == 0 && Logged("checked (value 0)")
               && logged_count("renodx_attila64: game code: stlf pair forms: StlfPairArm 0, their sites checked only")
                      == 0
               && !Logged("stlf sse4.1 forms"),
           "store-forward, StlfPairArm 0 and StlfSse41Arm 0 with Faster Game CPU Code 0: every site checked, no arm "
           "line");
  }
  struct Sse41Gate {
    const wchar_t* key = nullptr;
    const wchar_t* folder = nullptr;
    const char* line = nullptr;
  };
  static_assert(STLF_SSE41_ARM_NO_CPU_BIT == 2, "the key of the second case");
  for (const Sse41Gate& gate : std::initializer_list<Sse41Gate>{
           {.key = L"0", .folder = L"stlf_sse41_arm_off", .line = "SSE4.1 arm off"},
           {.key = L"2", .folder = L"stlf_no_sse41", .line = "no SSE4.1"}}) {
    // The SSE4.1 forms left out, each way there: the test key's no (StlfSse41Arm 0), and the CPU's (its answer read as
    // "no SSE4.1", STLF_SSE41_ARM_NO_CPU_BIT), which a CPU that has SSE4.1 reaches no other way. One line says which,
    // their sites are only checked and hold the game's bytes, no slot is asked for them, every other site and rewrite
    // is written. The first request asks for the ten other forms' slots and atan2_lrint's (95 bytes: 7 of slack and 8
    // a slot), and atan2_lrint's slot lies right behind the ten, inside that grant: a form behind the SSE4.1 forms'
    // slots needs this sentence of its own.
    write_ini(true, true);
    WritePrivateProfileStringW(INI_SECTION, INI_STLF_SSE41_ARM, gate.key, ini_path.c_str());
    const uintptr_t memory = next_code();
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(gate.folder, 0);
    const auto [slots, kernels] = maths_placed();
    const uintptr_t lrint_slot = lrint_placed().second;
    constexpr size_t GATED_SLOTS_BYTES = 95;
    constexpr size_t GATED_SLOTS = 10;
    static_assert(GATED_SLOTS == game_code::SLOT_FORM_COUNT - game_code::STLF_SSE41_FORMS);
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && kernels != 0 && slots == slots_at(memory)
               && lrint_slot == slots + (GATED_SLOTS * sizeof(uintptr_t))
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes + GATED_SLOTS_BYTES
               && logged_count(std::string("renodx_attila64: game code: stlf sse4.1 forms: ") + gate.line
                               + ", their sites checked only")
                      == 1
               && std::ranges::all_of(CALL_SITES,
                                      [&](const CallSite& call) {
                                        const Site& site = SITES[call.label];
                                        if (game_code::FORM_SLOT[call.form] < GATED_SLOTS
                                            || call.form == FORM_ATAN2_LRINT) {
                                          return logged_line(site_line(site, "applied")) && !holds_game_bytes(site);
                                        }
                                        return logged_line(site_line(site, "checked (check only)"))
                                               && holds_game_bytes(site);
                                      })
               && std::ranges::all_of(CODE_PATCHES,
                                      [&](const CodePatch& patch) {
                                        return logged_line(site_line(SITES[patch.label], "applied"));
                                      })
               && logged_line(stlf_kernels_line(kernels, GATED_SLOTS))
               && Logged("slots asked 95 B, granted 10 of 13 forms)") && !Logged("atan2_lrint off"),
           "multiply: without SSE4.1, or StlfSse41Arm 0, the three SSE4.1 forms get no slot and are only checked, said "
           "in one line; atan2_lrint's slot is right behind the ten others, every other site and rewrite is written");
    if (kernels != 0 && lrint_slot != 0) {
      uintptr_t lrint_entry = 0;
      std::memcpy(&lrint_entry, at(lrint_slot), sizeof(lrint_entry));
      Expect(lrint_entry == kernels + game_code::LRINT_BASE + game_code::LRINT_ENTRY
                 && lrint_sites_hold(true, [lrint_slot](const Site&) { return lrint_slot; }),
             "multiply: without the SSE4.1 forms atan2_lrint's slot holds its kernel and its sites call through it");
    }
    if (kernels != 0 && plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0 && !Logged("changed after we wrote it")
                 && !Logged("changed after we patched it"),
             "multiply, game start: only the asked slots are looked at again");
    }
  }
  {
    // StlfSse41Arm 0 and the loader's page without room for the first request (95 bytes): the next request is for the
    // ten other forms' slots alone (87 bytes) and is granted, so the step down starts at the asked forms and the
    // SSE4.1 forms get no slot from it either (a step down from every form would be granted all 13 here and write
    // the three multiply sites, on a CPU without SSE4.1 too). atan2_lrint has no slot in that grant: its sites are
    // plain atan2 sites.
    write_ini(true, true);
    WritePrivateProfileStringW(INI_SECTION, INI_STLF_SSE41_ARM, L"0", ini_path.c_str());
    const size_t used_before = near_code_used;
    failing_code_calls = 0b10;
    const auto [plugin, result] = init_case(L"stlf_sse41_arm_off_small_slots", 0);
    const uintptr_t kernels = maths_placed().second;
    constexpr size_t GATED_SLOTS_BYTES = 87;
    constexpr size_t GATED_SLOTS = 10;
    static_assert(GATED_SLOTS == game_code::SLOT_FORM_COUNT - game_code::STLF_SSE41_FORMS);
    Expect(result == 0 && failing_code_calls == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && kernels != 0
               && lrint_placed().second == 0
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes + GATED_SLOTS_BYTES
               && logged_count("renodx_attila64: game code: stlf sse4.1 forms: SSE4.1 arm off, their sites checked "
                               "only")
                      == 1
               && logged_count("renodx_attila64: game code: x87 maths: atan2_lrint off (no room for its slot), its 10 "
                               "sites as atan2")
                      == 1
               && std::ranges::all_of(CALL_SITES,
                                      [&](const CallSite& call) {
                                        const Site& site = SITES[call.label];
                                        if (game_code::FORM_SLOT[as_atan2(call.form)] < GATED_SLOTS) {
                                          return logged_line(site_line(site, "applied")) && !holds_game_bytes(site);
                                        }
                                        return logged_line(site_line(site, "checked (check only)"))
                                               && holds_game_bytes(site);
                                      })
               && logged_line(stlf_kernels_line(kernels, GATED_SLOTS))
               && Logged("slots asked 87 B, granted 10 of 13 forms)"),
           "multiply: with StlfSse41Arm 0 and the first request refused the ten other forms' slots are asked and "
           "granted, the three SSE4.1 forms' sites only checked on the game's bytes, atan2_lrint's written as atan2");
    if (kernels != 0 && plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0 && !Logged("changed after we wrote it")
                 && !Logged("changed after we patched it"),
             "multiply, first request refused, game start: only the asked slots are looked at again");
    }
  }
  {
    // StlfSse41Arm 0 with MathsLrintArm 0: no first request of atan2_lrint's, so the ten other forms' slots alone are
    // asked (87 bytes, granted at once), the SSE4.1 forms' sites are only checked, atan2_lrint's written as atan2 with
    // its arm's words, on the block without the lrint edits.
    write_ini(true, true);
    WritePrivateProfileStringW(INI_SECTION, INI_STLF_SSE41_ARM, L"0", ini_path.c_str());
    WritePrivateProfileStringW(INI_SECTION, INI_MATHS_LRINT_ARM, L"0", ini_path.c_str());
    const uintptr_t memory = next_code();
    const size_t used_before = near_code_used;
    const auto [plugin, result] = init_case(L"stlf_sse41_and_lrint_arms_off", 0);
    const auto [slots, kernels] = maths_placed();
    constexpr size_t GATED_SLOTS_BYTES = 87;
    constexpr size_t GATED_SLOTS = game_code::SLOT_FORM_COUNT - game_code::STLF_SSE41_FORMS;
    static_assert(GATED_SLOTS_BYTES == (sizeof(uintptr_t) - 1) + (GATED_SLOTS * sizeof(uintptr_t)));
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && kernels != 0 && slots == slots_at(memory)
               && lrint_placed().second == 0
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes + GATED_SLOTS_BYTES
               && logged_count("renodx_attila64: game code: stlf sse4.1 forms: SSE4.1 arm off, their sites checked "
                               "only")
                      == 1
               && logged_count("renodx_attila64: game code: x87 maths: atan2_lrint off (MathsLrintArm=0), its 10 "
                               "sites as atan2")
                      == 1
               && std::ranges::all_of(CALL_SITES,
                                      [&](const CallSite& call) {
                                        const Site& site = SITES[call.label];
                                        if (game_code::FORM_SLOT[as_atan2(call.form)] < GATED_SLOTS) {
                                          return logged_line(site_line(site, "applied")) && !holds_game_bytes(site);
                                        }
                                        return logged_line(site_line(site, "checked (check only)"))
                                               && holds_game_bytes(site);
                                      })
               && logged_line(stlf_kernels_line(kernels, GATED_SLOTS))
               && Logged("slots asked 87 B, granted 10 of 13 forms)")
               && block_is(kernels, game_code::KERNEL_BLOCK_PLAIN),
           "multiply: with StlfSse41Arm 0 and MathsLrintArm 0 one request asks for the ten other forms' slots, the "
           "three SSE4.1 forms' sites are only checked and atan2_lrint's written as atan2");
    if (kernels != 0 && plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0 && !Logged("changed after we wrote it")
                 && !Logged("changed after we patched it"),
             "multiply, both arms off, game start: only the asked slots are looked at again");
    }
  }
  {
    // One byte of the first window changed before the init: that row's group is out in the window's words, its check
    // site (the byte is in its compare window) in its own; every other group is in.
    write_ini(true, true);
    const StlfRow& first = STLF_ROWS[0];
    const uintptr_t changed = first.address + 2;
    const auto [plugin, result] = init_case(L"stlf_window_differs", changed);
    *at(changed) ^= 1;
    Expect(groups_in(plugin, result, 1, SITES[first.label], REFUSAL_DIFFERS)
               && row_sites_are("applied", "applied",
                                [&](const Site& site) -> const char* {
                                  if (site.label == first.label) return "skipped (DIFFERS)";
                                  return (site.label == first.closer) ? "skipped (NEIGHBOUR)" : nullptr;
                                })
               && stlf_windows_hold(true, first.label) && Logged("game code stubs"),
           "store-forward: a window that differs takes its group out alone in that site's words, nothing of it "
           "written; the other groups are in");
  }
  {
    // The loader refuses the first call site, after every rewrite in place went in: that call site's group alone is
    // out; every window stays ours, nothing is withdrawn or dropped, and the kernels' block stays.
    write_ini(true, true);
    const uintptr_t memory = next_code();
    failing_patch_calls = 1U << FIRST_CALL_SITE;
    const auto [plugin, result] = init_case(L"stlf_call_site_refused", 0);
    Expect(failing_patch_calls == 0
               && groups_in(plugin, result, 1, SITES[CALL_SITES[0].label], REFUSAL_WRITE_FAILED)
               && row_sites_are("applied", "applied",
                                [](const Site& site) -> const char* {
                                  return (site.label == CALL_SITES[0].label) ? "skipped (WRITE_FAILED)" : nullptr;
                                })
               && !Logged(": withdrawn (") && !Logged("check dropped (") && stlf_windows_hold(true)
               && copy_windows_hold(COPY_ALL) && !holds_game_bytes(copy16_site)
               && logged_line(stubs_line(stubs_at(memory, game_code::LEAD_GAP_BYTES))),
           "store-forward: a call site the loader refuses is out alone; every window stays ours, the 16-byte copy's "
           "site too");
    Expect(kernels_stand(memory), "store-forward: with call sites in the kernels' block stays");
  }
  {
    // The loader refuses the last rewrite in place: its group alone is out, its check site dropped; every earlier
    // window and the cell copy stay ours, every call site is written.
    write_ini(true, true);
    const size_t used_before = near_code_used;
    const StlfRow& last = STLF_ROWS.back();
    failing_patch_calls =
        1U << (1 + (std::ranges::find(CODE_PATCHES, last.label, &CodePatch::label) - CODE_PATCHES.begin()));
    const auto [plugin, result] = init_case(L"stlf_last_refused", 0);
    Expect(failing_patch_calls == 0
               && groups_in(plugin, result, 1, SITES[last.label], REFUSAL_WRITE_FAILED)
               && row_sites_are("applied", "applied",
                                [&](const Site& site) -> const char* {
                                  if (site.label == last.label) return "skipped (WRITE_FAILED)";
                                  return (site.label == last.closer) ? DROPPED : nullptr;
                                })
               && !Logged(": withdrawn (") && stlf_windows_hold(true, last.label) && Logged("x87 maths slots 0x")
               && copy_windows_hold(COPY_ALL) && near_code_used - used_before == ROW_NEAR_CODE,
           "store-forward: the last rewrite refused by the loader takes its group out alone, every other site in");
  }
  {
    // One byte of the element copy's first window changed before the init: its group is out, nothing of it written.
    // The first site says so in its own words, the second (the byte is in its compare window) in its own, the two
    // behind them and the check site in the group's; every other group is in.
    write_ini(true, true);
    const uintptr_t changed = COPY_ROWS[0].address + 2;
    const auto [plugin, result] = init_case(L"stlf_copy_differs", changed);
    *at(changed) ^= 1;
    Expect(groups_in(plugin, result, 1, copy_lead, REFUSAL_DIFFERS)
               && row_sites_are("applied", "applied",
                                [&](const Site& site) -> const char* {
                                  if (site.group != copy_lead.label) return nullptr;
                                  if (site.label == COPY_ROWS[0].label) return "skipped (DIFFERS)";
                                  return (site.label == COPY_ROWS[1].label) ? "skipped (NEIGHBOUR)" : "skipped (GROUP)";
                                })
               && copy_windows_hold(0) && stlf_windows_hold(true) && Logged("stlf kernels"),
           "store-forward: an element copy window that differs takes its group out alone, none of its four sites "
           "written; the other groups are in");
  }
  {
    // A byte of the 16-byte copy's site changed before the init: that call site alone is out, with a 0 for its
    // kernel's place in the store-forward kernels' line.
    const auto [copy, out_alone] =
        call_group_out(L"stlf_copy16_differs", 0, 0, copy16_site.address + game_code::CALL_SITE_SLOT_END, copy16_site,
                       REFUSAL_DIFFERS);
    Expect(out_alone && Logged("game code: stlf kernels 0 0x") && copy_windows_hold(COPY_ALL),
           "store-forward: the 16-byte copy's site with other bytes is out alone, a 0 for its kernel's place; the "
           "element copy stays in");
  }
  {
    // The loader refuses the element copy's fourth site after its first three went in: the three hold the game's
    // bytes again (read from memory), the check site is dropped, and every other group is in.
    write_ini(true, true);
    const size_t used_before = near_code_used;
    failing_patch_calls = 1U << (copy_patch_call + 3);
    const auto [plugin, result] = init_case(L"stlf_copy_last_refused", 0);
    Expect(failing_patch_calls == 0 && groups_in(plugin, result, 1, copy_lead, REFUSAL_WRITE_FAILED)
               && row_sites_are("applied", "applied",
                                [&](const Site& site) -> const char* {
                                  if (site.group != copy_lead.label) return nullptr;
                                  if (site.label == COPY_ROWS[3].label) return "skipped (WRITE_FAILED)";
                                  return (site.kind == SITE_CHECK) ? DROPPED : WITHDRAWN;
                                })
               && copy_windows_hold(0) && stlf_windows_hold(true) && Logged("x87 maths slots 0x")
               && Logged("stlf kernels") && near_code_used - used_before == ROW_NEAR_CODE,
           "store-forward: the element copy's fourth site refused by the loader takes its group out alone, its first "
           "three sites the game's bytes again");
  }
  {
    // The same refusal, and then the loader cannot put the third site's bytes back. No slots (every request for them
    // refused), so no call site's patch call lies between the two. The third site stays ours and says so; the first
    // and second are kept with it, since the third starts with the store of the second's last load: the three are the
    // game's copy of the element's first 16 bytes, and the game's own fourth site copies the rest.
    write_ini(true, true);
    const size_t used_before = near_code_used;
    failing_patch_calls =
        (1U << (copy_patch_call + 3))
        | (1U << (copy_patch_call + 4
                  + (&CODE_PATCHES.back()
                     - &*std::ranges::find(CODE_PATCHES, COPY_ROWS[3].label, &CodePatch::label))));
    failing_code_calls = ((uint32_t{1} << (game_code::SLOT_FORM_COUNT - FORM_MATHS_COUNT + 2)) - 1) << 1;
    const auto [plugin, result] = init_case(L"stlf_copy_third_left", 0);
    constexpr const char* KEPT = "kept (the site behind it could not be put back)";
    Expect(failing_patch_calls == 0 && failing_code_calls == 0
               && groups_in(plugin, result, 1, copy_lead, REFUSAL_WRITE_FAILED)
               && row_sites_are("applied", "checked (check only)",
                                [&](const Site& site) -> const char* {
                                  if (site.group != copy_lead.label) return nullptr;
                                  if (site.label == COPY_ROWS[3].label) return "skipped (WRITE_FAILED)";
                                  if (site.label == COPY_ROWS[2].label) return "its bytes could not be put back";
                                  return (site.kind == SITE_CHECK) ? DROPPED : KEPT;
                                })
               && copy_windows_hold(0b0111) && stlf_windows_hold(true)
               && near_code_used - used_before == game_code::LEAD_GAP_BYTES + stubs_bytes,
           "store-forward: an element copy site whose bytes cannot be put back is named and stays written, and the "
           "sites in front of it with it: the fourth alone is the game's");
  }

  // The sort entry site at the install step (a group of its own).
  std::printf("  the sort entry site: the install step\n");
  const Site& entry_site = SITES[LABEL_SORT_ENTRY_75A366];
  // The site as an init left it (no run's jump behind it): the call through its form's own slot, which holds its
  // kernel's place in the block, a cache line's start; the 16 bytes in front of and behind it the game's.
  const auto entry_site_written = [&] {
    const auto [slots, kernels] = maths_placed();
    if (kernels == 0) return false;
    std::array<uint8_t, 6> written = {0xff, 0x15};
    const auto displacement = static_cast<int32_t>(slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[FORM_SORT_ENTRY])
                                                   - (uintptr_t{entry_site.address} + game_code::CALL_SITE_SLOT_END));
    std::memcpy(written.data() + 2, &displacement, sizeof(displacement));
    uintptr_t entry = 0;
    std::memcpy(&entry, at(slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[FORM_SORT_ENTRY])), sizeof(entry));
    return entry_site.length == written.size()
           && std::memcmp(at(entry_site.address), written.data(), written.size()) == 0
           && std::memcmp(at(entry_site.address - SITE_MARGIN), entry_site.window.data(), SITE_MARGIN) == 0
           && std::memcmp(at(entry_site.address + entry_site.length),
                          entry_site.window.data() + SITE_MARGIN + entry_site.length, SITE_MARGIN)
                  == 0
           && entry == kernels + game_code::SORT_ENTRY_ENTRY && entry % game_code::BLOCK_ALIGNMENT == 0
           && std::memcmp(at(entry), game_code::SORT_ENTRY_KERNEL.data(), game_code::SORT_ENTRY_KERNEL.size()) == 0
           && logged_count("renodx_attila64: game code: sort entry kernel " + [entry] {
                char place[64];
                std::snprintf(place, sizeof(place), "%#zx (33 bytes)", entry);
                return std::string(place);
              }()) == 1;
  };
  // The form's slot changed for one game start: the row's changed word, and the form's line that many times.
  const auto entry_slot_changed = [&](const Plugin& plugin) {
    const uintptr_t slots = maths_placed().first;
    if (slots == 0) return false;
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    auto* slot = reinterpret_cast<uint8_t*>(slots + (game_code::FORM_SLOT[FORM_SORT_ENTRY] * sizeof(uintptr_t)));
    DWORD protection = 0;
    VirtualProtect(slot, 1, PAGE_EXECUTE_READWRITE, &protection);
    *slot ^= 1;
    plugin.game_started(&api);
    *slot ^= 1;
    VirtualProtect(slot, 1, protection, &protection);
    return (plugin.block->rows_changed.load() & GAME_CODE) != 0
           && logged_count("renodx_attila64: x87 maths slot sort_entry changed after we wrote it") == 1
           && !Logged("changed after we patched it");
  };
  {
    // All in.
    write_ini(true, true);
    const auto [plugin, result] = init_case(L"sort_entry_all_in", 0);
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && row_sites_are("applied", "applied", no_site_out)
               && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1 && !Logged("first out")
               && entry_site_written(),
           "sort entry: all in by default, the site the call through its own slot and no byte around it, the kernel "
           "on a cache line of its own, its line once");
    if (plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0 && !Logged("changed after we wrote it")
                 && !Logged("changed after we patched it") && entry_slot_changed(plugin),
             "sort entry, game start: unchanged gives no line; its changed slot is seen once, in its form's word");
    }
  }
  for (const auto& [folder, changed, refusal] :
       {std::tuple{L"sort_entry_differs", entry_site.address + 3, REFUSAL_DIFFERS},
        std::tuple{L"sort_entry_margin", entry_site.address - (SITE_MARGIN / 2), REFUSAL_NEIGHBOUR}}) {
    // A byte of the site, or of the margin in front of it, changed before the init: the site alone is out, with no
    // kernel line of its form; the form keeps its slot, which the game's start still looks at.
    const auto [copy, out_alone] = call_group_out(folder, 0, 0, changed, entry_site, refusal);
    const auto [slots, kernels] = maths_placed();
    uintptr_t entry = 0;
    if (out_alone) {
      std::memcpy(&entry, at(slots + (sizeof(uintptr_t) * game_code::FORM_SLOT[FORM_SORT_ENTRY])), sizeof(entry));
    }
    Expect(out_alone && !Logged("sort entry kernel") && Logged("sort result kernel")
               && entry == kernels + game_code::SORT_ENTRY_ENTRY,
           "sort entry: the site with other bytes, or behind a changed byte, is out alone in its own words, with no "
           "kernel line; its form's slot is written all the same");
    if (out_alone && copy.plugin.game_started != nullptr) {
      Expect(entry_slot_changed(copy.plugin),
             "sort entry, game start: the slot of a form whose site is out is looked at");
    }
  }
  {
    // The loader refuses a call site in front of it in the table, the first one and then the sort result's second:
    // that site alone is out, the sort entry site behind it is written through its slot, and the block stays.
    const auto [first_copy, first_out] = call_group_out(L"sort_entry_first_call_refused", 1U << FIRST_CALL_SITE, 0, 0,
                                                        SITES[CALL_SITES[0].label], REFUSAL_WRITE_FAILED);
    Expect(first_out && entry_site_written(),
           "sort entry: the first call site refused by the loader stops no later one: the sort entry site is written");
    refused_patch = [](uintptr_t at) { return at == SITES[LABEL_SORT_RESULT_75A49E].address; };
    const auto [sort_copy, sort_out] = call_group_out(L"sort_entry_sort_result_refused", 0, 0, 0,
                                                      SITES[LABEL_SORT_RESULT_75A49E], REFUSAL_WRITE_FAILED);
    refused_patch = nullptr;
    Expect(sort_out && entry_site_written() && Logged("sort result kernel"),
           "sort entry: the sort result's second site refused by the loader is out alone: its first site and the "
           "sort entry site are written");
    refused_patch = [](uintptr_t at) { return at == SITES[LABEL_SORT_ENTRY_75A366].address; };
    const auto [entry_copy, entry_out] = call_group_out(L"sort_entry_refused", 0, 0, 0, entry_site,
                                                        REFUSAL_WRITE_FAILED);
    refused_patch = nullptr;
    Expect(entry_out && holds_game_bytes(entry_site) && !Logged("sort entry kernel") && Logged("sort result kernel"),
           "sort entry: its own site refused by the loader is out alone, the game's bytes, with no kernel line");
  }

  // The row behind other rows of the plugin: the lead in front of its stubs is the part of the gap that those rows'
  // code near the game (the loader's block for each hook, each mid-function site's stub) does not cover, and only
  // code that was really taken counts (main.cpp near_code_ours). The fake loader's hook leaves a jump at its site and
  // a mid-function site keeps the plugin's, so those sites' bytes are put back around each case.
  std::printf("  the row behind other rows' code near the game\n");
  {
    const Site& tick_site = SITES[LABEL_TICK_ENTRY];
    constexpr uint32_t UNIT_LOD = RowBit(ROW_UNIT_LOD);
    constexpr uint32_t SPRITES = RowBit(ROW_SPRITES);
    // Every row with a site but the sprite shadows row (which asks after the game code row). The sound guard row, the
    // soldier runs row and the parallel effects row are among them: the relay, the block for the loops' copies, then the
    // jumps of the effect update's two calls are the last requests of an init, behind the stubs and the maths slots.
    constexpr size_t SOUND_RELAY_BYTES = sound_guard::RELAY.size();
    constexpr size_t BEHIND_STUBS_BYTES =
        MATHS_SLOTS_BYTES + SOUND_RELAY_BYTES + (soldier_runs::COPY_ALIGNMENT - 1) + soldier_runs::COPY_BYTES
        + (2 * effect_calls::JUMP_BLOCK_BYTES);
    constexpr uint32_t EVERY_ROW = [] {
      uint32_t rows = 0;
      for (const Site& site : SITES) {
        rows |= RowBit(static_cast<Row>(site.row));
      }
      return rows & ~RowBit(ROW_SPRITE_SHADOWS);
    }();
    // What the hooks and mid-function sites of `rows` in front of the table's site `end` take of code memory, and in
    // how many requests: computed from the table, so a later site needs no edit here.
    struct NearUse {
      size_t bytes = 0;
      uint32_t requests = 0;
    };
    constexpr auto near_use = [](uint32_t rows, size_t end = SITES.size()) {
      NearUse use;
      for (size_t index = 0; index < end; ++index) {
        const Site& site = SITES[index];
        if ((rows & RowBit(static_cast<Row>(site.row))) == 0) continue;
        if (site.kind == SITE_HOOK) {
          use.bytes += LOADER_HOOK_BYTES;
          ++use.requests;
        } else if (site.kind == SITE_MID) {
          use.bytes += trampoline::MID_STUB_FIXED_BYTES + site.length;
          ++use.requests;
        }
      }
      return use;
    };
    constexpr uint32_t EVERY_ROW_REQUESTS = near_use(EVERY_ROW).requests;
    constexpr size_t EVERY_ROW_BYTES = near_use(EVERY_ROW).bytes;
    // The table's first site of `kind` in `row`: the one the refusal cases have refused.
    constexpr auto first_site = [](Row row, SiteKind kind) {
      const auto found =
          std::ranges::find_if(SITES, [row, kind](const Site& site) { return site.row == row && site.kind == kind; });
      return static_cast<size_t>(found - SITES.begin());
    };
    constexpr size_t LOD_HOOK = first_site(ROW_UNIT_LOD, SITE_HOOK);
    constexpr size_t SPRITE_MID = first_site(ROW_SPRITES, SITE_MID);
    static_assert(LOD_HOOK < SITES.size() && SPRITE_MID < SITES.size());
    const Site& lod_site = SITES[LOD_HOOK];
    const Site& sprite_site = SITES[SPRITE_MID];
    // The sound guard row's written fields and the effect update's two calls (no sites of the table) too: a case before
    // this one may have pointed them at its relay and jumps, and a call that differs asks for no jump; and
    // the shadow length's no-op.
    const auto restore_sites = [&] {
      for (const Site& site : SITES) {
        if (site.kind != SITE_HOOK && site.kind != SITE_MID && site.row != ROW_SOUND_GUARD
            && site.label != LABEL_SHADOW_LENGTH_UNDER) {
          continue;
        }
        std::memcpy(at(site.address), site.window.data() + SITE_MARGIN, site.length);
      }
      for (const effect_calls::Call* call : {&effect_calls::ADD_CALL, &effect_calls::TYPE_CALL}) {
        std::memcpy(at(call->site.address), call->site.window.data() + SITE_MARGIN, call->site.length);
      }
    };
    // `value_key`: a key of [Attila64Plugin.Values] set to `value_text` for this init (nullptr: none).
    const auto rows_case = [&](const wchar_t* folder, uint32_t rows, uintptr_t changed = 0,
                               const wchar_t* value_key = nullptr, const wchar_t* value_text = L"0") {
      DeleteFileW(ini_path.c_str());
      WritePrivateProfileStringW(INI_SECTION, INI_TWEAKS, L"0", ini_path.c_str());
      // These cases count, refuse and read the fake loader's page (the test key OwnNearCodeArm 0).
      WritePrivateProfileStringW(INI_SECTION, INI_OWN_NEAR_CODE_ARM, L"0", ini_path.c_str());
      // A row off by default goes in by its key 1.
      for (uint32_t row = 0; row < ROW_COUNT; ++row) {
        const bool row_in = (rows & RowBit(static_cast<Row>(row))) != 0;
        if (row_in && (ROWS_OFF_BY_DEFAULT & RowBit(static_cast<Row>(row))) == 0) continue;
        WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[row], (row_in ? L"1" : L"0"), ini_path.c_str());
      }
      if (value_key != nullptr) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, value_key, value_text, ini_path.c_str());
      }
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SOLDIER_POOL, L"0", ini_path.c_str());  // as write_ini
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SCENERY_POOL, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_VEGETATION_POOL, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_DETAIL_POOL, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FATIGUE_MEMO, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_SECTION, INI_POSE_MULTIPLY, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_HAS_ITEMS, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FLAG_AHEAD, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SOLDIERS_AHEAD, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PART_COPY, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_BARRICADE_SEARCH, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_STEP_AHEAD, L"0", ini_path.c_str());
      // The step pieces row asks for its relay behind the sound guard's (step_pieces_test.cpp has its cases), the early
      // soldier sort for its two hooks (early_sort_test.cpp) and the picking lists for their one (pack_window_test.cpp):
      // off here, so the code memory these cases count is the other rows'.
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_STEP_PIECES_FIRST, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_EARLY_SOLDIER_SORT, L"0", ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PICKING_LISTS, L"0", ini_path.c_str());
      restore_sites();
      return init_case(folder, changed);
    };
    // One battle tick as the game calls it, through the DLL's hook. The site's own bytes are the game's push r15,
    // push r14, push r12, which the fake loader's trampoline runs before it jumps behind the site: for the call the
    // game's code there is `pop r12; pop r14; pop r15; xor eax, eax; ret` (in the game's image: the trampoline is
    // code near the game, which these cases must not write).
    constexpr std::array<uint8_t, 6> TICK_PUSHES = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54};
    constexpr std::array<uint8_t, 9> TICK_BACK = {0x41, 0x5c, 0x41, 0x5e, 0x41, 0x5f, 0x31, 0xc0, 0xc3};
    const auto tick_once = [&] {
      uint8_t* behind_site = at(tick_site.address + tick_site.length);
      std::array<uint8_t, TICK_BACK.size()> game_code_behind = {};
      std::memcpy(game_code_behind.data(), behind_site, game_code_behind.size());
      std::memcpy(behind_site, TICK_BACK.data(), TICK_BACK.size());
      using TickCall = uint32_t (ATTILA64_GAME_CALL*)(uint8_t*, void*);
      const bool returned = std::equal(TICK_PUSHES.begin(), TICK_PUSHES.end(), tick_site.window.begin() + SITE_MARGIN)
                            && tick_site.length == TICK_PUSHES.size()
                            && reinterpret_cast<TickCall>(uintptr_t{tick_site.address})(nullptr, nullptr) == 0;
      std::memcpy(behind_site, game_code_behind.data(), game_code_behind.size());
      return returned;
    };
    const auto watch_lines = [&logged_count](const char* words) {
      return logged_count(std::string("renodx_attila64: near code before the game code row ") + words);
    };

    // This section's cases set their refusals before rows_case, which so cannot take them off: none is left over
    // from the cases before it.
    failing_patch_calls = 0;
    lying_patch_calls = 0;
    failing_code_calls = 0;
    {
      // The loader stand-in's block for a hook is its own number (fake_loader.hpp FakeHook), the plugin's count is
      // loader_api.h's.
      restore_sites();
      const size_t used_before = near_code_used;
      Expect(api.hook(lod_site.address, lod_site.window.data() + SITE_MARGIN, lod_site.length, at(lod_site.address)) != nullptr
                 && near_code_used - used_before == LOADER_HOOK_BYTES,
             "near code: one hook of the loader's takes LOADER_HOOK_BYTES of its code memory");
    }
    {
      // The unit lod row's and the sprites row's hooks and mid-function stubs in front: less than the gap, so the
      // lead is the rest of it.
      constexpr size_t BEFORE = near_use(UNIT_LOD | SPRITES).bytes;
      static_assert(BEFORE < game_code::LEAD_GAP_BYTES);
      constexpr size_t LEAD = game_code::LEAD_GAP_BYTES - BEFORE;
      const uintptr_t memory = next_code();
      const uintptr_t stubs = stubs_at(memory + BEFORE, LEAD);
      const size_t used_before = near_code_used;
      const auto [plugin, result] = rows_case(L"near_code_two_rows", GAME_CODE | UNIT_LOD | SPRITES);
      Expect(result == 0 && rows_are(plugin, GAME_CODE | UNIT_LOD | SPRITES, 0, GAME_CODE | UNIT_LOD | SPRITES)
                 && logged_line(site_line(lod_site, "applied")) && logged_line(site_line(sprite_site, "applied"))
                 && logged_line(stubs_line(stubs)),
             "near code: the row in behind the unit lod row's hook and the sprites row's stub");
      Expect(rows_stub_is_in(stubs) && near_code_used - used_before == BEFORE + LEAD + stubs_bytes + MATHS_SLOTS_BYTES
                 && stubs - memory >= game_code::LEAD_GAP_BYTES,
             "near code: a hook and a mid-function stub in front shorten the lead by their bytes, the stubs still a "
             "gap past the plugin's first block");
    }
    {
      // The sprites row's first mid-function stub gets no code memory (the request after those of the sites in front
      // of it; the loader asks for a hook's block the same way): nothing was taken for it or for the row's later
      // sites, so they do not count.
      constexpr size_t TAKEN = near_use(UNIT_LOD).bytes + near_use(SPRITES, SPRITE_MID).bytes;
      constexpr uint32_t REQUESTS_BEFORE = near_use(UNIT_LOD | SPRITES, SPRITE_MID).requests;
      static_assert(TAKEN < game_code::LEAD_GAP_BYTES && REQUESTS_BEFORE < 32);
      constexpr size_t LEAD = game_code::LEAD_GAP_BYTES - TAKEN;
      const uintptr_t memory = next_code();
      const uintptr_t stubs = stubs_at(memory + TAKEN, LEAD);
      const size_t used_before = near_code_used;
      failing_code_calls = uint32_t{1} << REQUESTS_BEFORE;
      const auto [plugin, result] = rows_case(L"near_code_mid_refused", GAME_CODE | UNIT_LOD | SPRITES);
      Expect(result == 0 && failing_code_calls == 0
                 && rows_are(plugin, GAME_CODE | UNIT_LOD, 0, GAME_CODE | UNIT_LOD | SPRITES)
                 && (plugin.block->rows_refused & SPRITES) != 0
                 && logged_line(site_line(sprite_site, "skipped (NO_MEMORY)")) && logged_line(stubs_line(stubs)),
             "near code: the sprites row's stub without code memory leaves that row out, the game code row in");
      Expect(rows_stub_is_in(stubs) && near_code_used - used_before == TAKEN + LEAD + stubs_bytes + MATHS_SLOTS_BYTES
                 && stubs - memory >= game_code::LEAD_GAP_BYTES,
             "near code: a refused mid-function stub is not counted, the lead is the gap less the code taken");
    }
    {
      // The loader refuses the unit lod row's first hook (the first hook call of these rows): it took no code memory,
      // nor do the row's later sites, so the gap less what the row took before is asked for.
      constexpr size_t TAKEN = near_use(UNIT_LOD, LOD_HOOK).bytes;
      static_assert(TAKEN < game_code::LEAD_GAP_BYTES);
      constexpr size_t LEAD = game_code::LEAD_GAP_BYTES - TAKEN;
      const uintptr_t memory = next_code();
      const uintptr_t stubs = stubs_at(memory + TAKEN, LEAD);
      const size_t used_before = near_code_used;
      failing_hook_calls = 1;
      const auto [plugin, result] = rows_case(L"near_code_hook_refused", GAME_CODE | UNIT_LOD);
      Expect(result == 0 && failing_hook_calls == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE | UNIT_LOD)
                 && (plugin.block->rows_refused & UNIT_LOD) != 0
                 && logged_line(site_line(lod_site, "skipped (NO_MEMORY)")) && logged_line(stubs_line(stubs)),
             "near code: the unit lod row's hook refused leaves that row out, the game code row in");
      Expect(rows_stub_is_in(stubs) && near_code_used - used_before == TAKEN + LEAD + stubs_bytes + MATHS_SLOTS_BYTES
                 && stubs - memory >= game_code::LEAD_GAP_BYTES,
             "near code: a refused hook is not counted, the gap is in front of the stubs");
    }
    {
      // Every row in front: more than the gap, so no lead at all (and no size wrapped below zero), the stubs on the
      // cache line after the last mid-function stub.
      static_assert(EVERY_ROW_BYTES >= game_code::LEAD_GAP_BYTES);
      const uintptr_t memory = next_code();
      const uintptr_t stubs = stubs_at(memory + EVERY_ROW_BYTES, 0);
      const size_t used_before = near_code_used;
      const auto [plugin, result] = rows_case(L"near_code_every_row", EVERY_ROW);
      Expect(result == 0 && rows_are(plugin, EVERY_ROW, 0, EVERY_ROW)
                 && plugin.block->rows_refused == RowBit(ROW_SPRITE_SHADOWS)
                 && logged_line(stubs_line(stubs)),
             "near code: every row but the sprite shadows row in, the game code row behind them");
      Expect(rows_stub_is_in(stubs)
                 && near_code_used - used_before == EVERY_ROW_BYTES + stubs_bytes + BEHIND_STUBS_BYTES
                 && stubs - memory >= game_code::LEAD_GAP_BYTES,
             "near code: with more than the gap in front no lead is taken, the stubs right behind the other rows' "
             "code, the sound guard's relay, the soldier loops' block and the effect calls' jumps last");
      // The first battle tick compares the code in front of the stubs with what init left, once.
      Expect(watch_lines("unchanged since init") == 0 && tick_once() && watch_lines("unchanged since init") == 1
                 && tick_once() && watch_lines("unchanged since init") == 1 && watch_lines("CHANGED since init") == 0,
             "near code: the first battle tick finds the code in front of the stubs unchanged, in one line");
    }
    {
      // The same start on a page with nothing left for the row's stubs (the request after every hook's and stub's).
      // With no lead there is no smaller request, so the sprite group is out; a second request of the same size would
      // find this stand-in's next answer, a yes, and put the group in. The row's other groups stay in.
      static_assert(EVERY_ROW_REQUESTS < 64);
      const size_t used_before = near_code_used;
      failing_code_calls = uint64_t{1} << EVERY_ROW_REQUESTS;
      const auto [plugin, result] = rows_case(L"near_code_full_page", EVERY_ROW);
      Expect(result == 0 && failing_code_calls == 0 && rows_are(plugin, EVERY_ROW, 0, EVERY_ROW)
                 && logged_line(site_line(HALF_SITE, "skipped (NO_MEMORY)"))
                 && logged_line(site_line(ROWS_SITE, "skipped (GROUP)")) && !Logged("game code stubs")
                 && holds_game_bytes(ROWS_SITE)
                 && near_code_used - used_before == EVERY_ROW_BYTES + BEHIND_STUBS_BYTES,
             "near code: no code memory for the stubs behind every row takes the sprite group out, with one request "
             "(the maths slots, the sound guard's relay, the soldier loops' block and the effect calls' jumps still get "
             "their own)");
      Expect(tick_once() && !Logged("near code before the game code row"),
             "near code: without the stubs the battle tick compares nothing");
    }
    {
      // A byte of the plugin's first block (the last of the loader's block for a hook, past its code) written after
      // init: the first tick says so.
      const uintptr_t memory = next_code();
      const auto [plugin, result] = rows_case(L"near_code_changed", GAME_CODE | RowBit(ROW_HAND_OVER));
      *at(memory + LOADER_HOOK_BYTES - 1) ^= 1;
      Expect(result == 0 && tick_once() && watch_lines("CHANGED since init") == 1 && tick_once()
                 && watch_lines("CHANGED since init") == 1 && watch_lines("unchanged since init") == 0,
             "near code: a byte in front of the stubs written after init is said at the first battle tick, in one line");
      *at(memory + LOADER_HOOK_BYTES - 1) ^= 1;
    }
    {
      // The maths kernels' latches at the battle tick: nothing before a kernel ran; the forms whose fast path has
      // stored; the FP state of a call that missed the gate, once.
      const auto [plugin, result] = rows_case(L"maths_latch_lines", GAME_CODE | RowBit(ROW_HAND_OVER));
      const size_t kernels = maths_placed().second;
      Expect(result == 0 && kernels != 0 && tick_once() && !Logged("x87 maths used") && !Logged("x87 maths found"),
             "maths, latches: no line at a battle tick before a kernel ran");
      if (kernels != 0) {
        maths_ready(kernels);
        CpuState in = random_state();
        // The first site is an atan2_lrint site: its form's word, the line's last, and not atan2's.
        window_run(0, MATHS_FAST[FORM_ATAN2], in, CONTROL_WORD_DEFAULT);
        Expect(tick_once() && tick_once()
                   && logged_count("renodx_attila64: game code: x87 maths used (atan2 0, sincos 0, atan_i16 0, sin 0, "
                                   "atan2_lrint 1)")
                          == 1
                   && !Logged("x87 maths found"),
               "maths, latches: the form whose fast path stored is said at the next battle tick, in one line");
        in.mxcsr = MXCSR_ROUND_DOWN;
        window_run(0, MATHS_FAST[FORM_ATAN2], in, CONTROL_WORD_DEFAULT);
        Expect(tick_once() && tick_once()
                   && logged_count("renodx_attila64: game code: x87 maths found cw 0x27f mxcsr 0x3f80")
                          == 1,
               "maths, latches: the FP state of a call that missed the gate is said once");
      }
    }
    {
      // The loader passes over a page of its own size before the row's request: the plugin's first block is not one
      // run in front of the stubs in the loader's page. Said at init, and the tick reads nothing.
      const uintptr_t memory = next_code();
      const size_t used_before = near_code_used;
      skipping_code_calls = uint64_t{1} << EVERY_ROW_REQUESTS;
      code_skip_bytes = LOADER_NEAR_CODE_BYTES;
      const auto [plugin, result] = rows_case(L"near_code_far", EVERY_ROW);
      code_skip_bytes = 0;
      Expect(result == 0 && skipping_code_calls == 0 && rows_are(plugin, EVERY_ROW, 0, EVERY_ROW)
                 && logged_line(stubs_line(stubs_at(memory + EVERY_ROW_BYTES + LOADER_NEAR_CODE_BYTES, 0)))
                 && near_code_used - used_before
                        == EVERY_ROW_BYTES + LOADER_NEAR_CODE_BYTES + stubs_bytes + BEHIND_STUBS_BYTES
                 && Logged("near code before the game code row: not one run in front of its stubs (from ")
                 && Logged("), not compared"),
             "near code: stubs more than the loader's page past the plugin's first block: the row in, the code in "
             "front said not to be compared");
      Expect(tick_once() && !Logged("since init"),
             "near code: code that is not one run in front of the stubs is not read at the battle tick");
    }
    // A page between the plugin's blocks and the stubs that cannot be read for certain: without read access by its
    // protection (the first: this one the processor still reads, so a compare that went on would show in the tick's
    // line), not committed, without any access, a guard page. Said at init, and neither init nor the tick reads it.
    struct Unreadable {
      const wchar_t* folder = nullptr;
      DWORD protect = 0;  // 0 = decommitted
    };
    for (const Unreadable& unreadable : {Unreadable{.folder = L"near_code_execute_only", .protect = PAGE_EXECUTE},
                                         Unreadable{.folder = L"near_code_not_committed", .protect = 0},
                                         Unreadable{.folder = L"near_code_no_access", .protect = PAGE_NOACCESS},
                                         Unreadable{.folder = L"near_code_guard_page",
                                                    .protect = PAGE_EXECUTE_READWRITE | PAGE_GUARD}}) {
      // The other rows' code ends on a page of the system's, the loader passes over the next one: the range from the
      // plugin's first block to the stubs fits the loader's page.
      static_assert(EVERY_ROW_BYTES + PAGE_BYTES <= LOADER_PAGE_BYTES);
      if (const size_t to_page_end = (PAGE_BYTES - (next_code() + EVERY_ROW_BYTES) % PAGE_BYTES) % PAGE_BYTES;
          to_page_end != 0) {
        api.code_near_game(to_page_end);
      }
      const uintptr_t memory = next_code();
      uint8_t* page = at(memory + EVERY_ROW_BYTES);
      DWORD before = 0;
      bool closed = false;
      if (unreadable.protect == 0) {
        closed = VirtualFree(page, PAGE_BYTES, MEM_DECOMMIT) != FALSE;
      } else {
        closed = VirtualProtect(page, PAGE_BYTES, unreadable.protect, &before) != FALSE;
      }
      skipping_code_calls = uint64_t{1} << EVERY_ROW_REQUESTS;
      code_skip_bytes = PAGE_BYTES;
      const auto [plugin, result] = rows_case(unreadable.folder, EVERY_ROW);
      code_skip_bytes = 0;
      Expect(closed && result == 0 && skipping_code_calls == 0 && rows_are(plugin, EVERY_ROW, 0, EVERY_ROW)
                 && logged_line(stubs_line(memory + EVERY_ROW_BYTES + PAGE_BYTES))
                 && Logged("near code before the game code row: not all readable memory up to its stubs (from ")
                 && Logged("), not compared"),
             "near code: a page in front of the stubs that cannot be read: the row in, the code in front said not to "
             "be compared");
      Expect(tick_once() && !Logged("since init"),
             "near code: code with a page that cannot be read in it is not read at the battle tick");
      if (unreadable.protect == 0) {
        Expect(VirtualAlloc(page, PAGE_BYTES, MEM_COMMIT, PAGE_EXECUTE_READWRITE) == page,
               "near code: the page committed again");
      } else {
        Expect(VirtualProtect(page, PAGE_BYTES, PAGE_EXECUTE_READWRITE, &before) != FALSE,
               "near code: the page's access back");
      }
    }
    // The sound guard row (sound_guard.hpp) through the DLL's own init and game start, on the game's own code: its
    // relay installed behind the game code row's memory, the game's tail-call function run through it against the
    // game's own mix, the stand-aside for each of the six ranges, the key, the refusals, the game-start line and the
    // first-skip line. Each case has a control on which its checks must fail. A changed byte is flipped back after
    // its case; the row's fields are put back by rows_case.
    std::printf("  the sound guard row\n");
    {
      constexpr uint32_t SOUND = RowBit(ROW_SOUND_GUARD);
      constexpr uint32_t HAND_OVER = RowBit(ROW_HAND_OVER);
      constexpr uint32_t WITH_CODE = GAME_CODE | HAND_OVER | SOUND;
      // The game code row's memory behind the hand-over row's hooks and stubs, without the relay.
      constexpr size_t CODE_ROWS_BYTES = std::max(near_use(HAND_OVER).bytes, game_code::LEAD_GAP_BYTES);
      constexpr uint32_t CODE_ROWS_REQUESTS = near_use(HAND_OVER).requests + 2;  // the stubs, the maths slots
      std::vector<Site> sound_sites;
      std::ranges::copy_if(SITES, std::back_inserter(sound_sites), [](const Site& site) { return site.row == ROW_SOUND_GUARD; });
      const auto fields_are_the_games = [&] { return std::ranges::all_of(sound_sites, holds_game_bytes); };
      const auto site_lines = [&](const char* state) {
        return std::ranges::count_if(sound_sites, [&](const Site& site) { return logged_line(site_line(site, state)); });
      };
      // The first line that holds `text`; SIZE_MAX without one, so that no order holds with a missing line.
      const auto line_index = [](const char* text) {
        const std::shared_lock lock(log_mutex);
        const auto found = std::ranges::find_if(log_lines, [text](const std::string& line) {
          return line.find(text) != std::string::npos;
        });
        return ((found == log_lines.end()) ? SIZE_MAX : static_cast<size_t>(found - log_lines.begin()));
      };
      // The relay's start and end and the first-skip byte's address, from the row's line; zeros without it.
      const auto relay_line = [] {
        std::array<size_t, 3> numbers = {};
        const std::shared_lock lock(log_mutex);
        for (const std::string& line : log_lines) {
          if (sscanf_s(line.c_str(), "renodx_attila64: sound guard: in (5 sites), relay %zx..%zx, byte at %zx",
                       &numbers[0], &numbers[1], &numbers[2])
              == 3) {
            return numbers;
          }
        }
        return std::array<size_t, 3>{};
      };
      // D1's checks: the row installed by an init that started at `memory` with `used_before` bytes handed out.
      const auto installed = [&](const Plugin& plugin, int result, uintptr_t memory, size_t used_before) {
        const auto [relay, relay_end, skip_byte] = relay_line();
        if (result != 0 || relay == 0) return false;
        const auto expected_relay = sound_guard::FillRelay(relay, SOUND_MIX, skip_byte);
        int32_t relay_jump = 0;
        std::memcpy(&relay_jump, at(relay + sound_guard::RELAY_JUMP + 1), sizeof(relay_jump));
        bool fields_decode = true;
        for (const Site& site : sound_sites) {
          int32_t rel32 = 0;
          std::memcpy(&rel32, at(site.address), sizeof(rel32));
          fields_decode = fields_decode && uintptr_t{site.address} + site.length + rel32 == relay;
        }
        return (plugin.block->rows_tried & plugin.block->rows_applied & SOUND) != 0
               && (plugin.block->rows_refused & SOUND) == 0 && site_lines("applied") == 5 && fields_decode
               && relay_end == relay + SOUND_RELAY_BYTES
               && std::memcmp(at(relay), expected_relay.data(), expected_relay.size()) == 0
               && relay + sound_guard::RELAY_JUMP + 5 + relay_jump == SOUND_MIX
               // The place: the last request of the init, right behind the game code row's stubs and slots, and
               // nothing but the relay's own bytes taken for the row.
               && relay == memory + CODE_ROWS_BYTES + stubs_bytes + MATHS_SLOTS_BYTES && relay_end == next_code()
               && near_code_used - used_before == CODE_ROWS_BYTES + stubs_bytes + MATHS_SLOTS_BYTES + SOUND_RELAY_BYTES
               && line_index("game code: x87 maths slots ") < line_index("sound guard: in (5 sites)")
               && line_index("sound guard: in (5 sites)") < line_index("game code: sqrt sites ")
               && line_index("game code: sqrt sites ") != SIZE_MAX
               && Logged("list warm off, sound guard on") && !Logged("is not the game's (another guard");
      };
      // D4's checks: the row out by its key.
      const auto key_off = [&](const Plugin& plugin, int result) {
        return result == 0 && (plugin.block->rows_tried & SOUND) == 0 && (plugin.block->rows_applied & SOUND) == 0
               && site_lines("skipped (OFF)") == 5 && Logged("list warm off, sound guard off") && relay_line()[0] == 0
               && fields_are_the_games();
      };
      // The game's own tail-call function in front of the mix (0x36f9260: rsi = source, rdx = destination, xmm0 = start
      // gain, xmm1 = end gain, cx = frames; the step is (end - start) x (its constant / frames)), and the mix itself.
      using TailFn = void(ATTILA64_GAME_CALL*)(void*, float*, float*, float, float, uint32_t) noexcept;
      using MixFn = void(ATTILA64_GAME_CALL*)(float*, float*, float, float, uint32_t) noexcept;
      const auto tail_function = reinterpret_cast<TailFn>(uintptr_t{SOUND_RANGES[1].lo});
      const auto game_mix = reinterpret_cast<MixFn>(uintptr_t{SOUND_MIX});
      constexpr uint32_t FRAMES = 64;
      constexpr float START_GAIN = 0.25f;
      constexpr float END_GAIN = 0.8125f;
      struct alignas(16) Buffer {
        std::array<float, FRAMES> samples = {};
      };
      Buffer source;
      Buffer filled;
      for (uint32_t frame = 0; frame < FRAMES; ++frame) {
        source.samples[frame] = 0.001f * static_cast<float>(frame + 1);
        filled.samples[frame] = 1e-9f * static_cast<float>(frame + 1);
      }
      size_t code_rows_sites = 0;  // D4's game-start count: the same rows without the sound guard's

      {
        // D4, and the count of sites the other rows of these cases have in.
        const auto [plugin, result] = rows_case(L"sound_key_0", GAME_CODE | HAND_OVER);
        Expect(key_off(plugin, result), "sound, D4: SoundGuard=0: five skipped (OFF) lines, the row off and not tried, "
                                        "no relay");
        if (plugin.game_started != nullptr) {
          plugin.game_started(&api);
          const std::shared_lock lock(log_mutex);
          for (const std::string& line : log_lines) {
            sscanf_s(line.c_str(), "renodx_attila64: game started: %zu sites unchanged", &code_rows_sites);
          }
        }
        Expect(code_rows_sites != 0 && !Logged("sound guard: in"), "sound, D4: no line of the row at game start");
      }
      {
        // D1, D2, D7, D8 on one copy.
        const uintptr_t memory = next_code();
        const size_t used_before = near_code_used;
        const auto [plugin, result] = rows_case(L"sound_in", WITH_CODE);
        const bool in = installed(plugin, result, memory, used_before);
        Expect(in, "sound, D1: five applied lines, the relay's line, the row tried and applied, the five fields decode to "
                   "one relay that is the relay-fill function's bytes with its jmp to the mix; the relay's 37 bytes the "
                   "last request, behind the maths step's lines and before the square root step's");
        Expect(!key_off(plugin, result), "sound, D4 control: the installed row fails D4's checks");
        const size_t skip_byte = relay_line()[2];
        if (in) {
          // D2: the game's function through the relay against the game's own mix called directly, bit for bit.
          Buffer through_relay = filled;
          Buffer reference = filled;
          Buffer flipped = filled;
          float unit = 0.f;
          std::memcpy(&unit, at(0x36f9279 + 0x8c687), sizeof(unit));
          volatile float frames_value = static_cast<float>(FRAMES);
          volatile float gain_range = END_GAIN - START_GAIN;
          const float step = gain_range * (unit / frames_value);
          tail_function(nullptr, source.samples.data(), through_relay.samples.data(), START_GAIN, END_GAIN, FRAMES);
          game_mix(source.samples.data(), reference.samples.data(), START_GAIN, step, FRAMES);
          uint32_t start_bits = 0;
          std::memcpy(&start_bits, &START_GAIN, sizeof(start_bits));
          start_bits ^= 1;
          float flipped_start = 0.f;
          std::memcpy(&flipped_start, &start_bits, sizeof(flipped_start));
          game_mix(source.samples.data(), flipped.samples.data(), flipped_start, step, FRAMES);
          Expect(unit == 1.0f && std::memcmp(&through_relay, &reference, sizeof(reference)) == 0
                     && std::memcmp(&through_relay, &filled, sizeof(filled)) != 0 && *at(skip_byte) == 0,
                 "sound, D2: the game's tail-call function through the relay mixes exactly as the game's own mix "
                 "called directly, the first-skip byte 0");
          Expect(std::memcmp(&flipped, &reference, sizeof(reference)) != 0,
                 "sound, D2 control: the reference with the start gain's lowest bit flipped differs");
          // D8's control first: only valid calls so far, two ticks, no line.
          Expect(tick_once() && tick_once() && !Logged("a mix with a null buffer was skipped"),
                 "sound, D8 control: without a skipped mix two battle ticks print no line");
          Buffer untouched = filled;
          tail_function(nullptr, nullptr, untouched.samples.data(), START_GAIN, END_GAIN, FRAMES);
          Expect(std::memcmp(&untouched, &filled, sizeof(filled)) == 0 && *at(skip_byte) == 1,
                 "sound, D2: with a null source the game's function returns, the destination untouched, the "
                 "first-skip byte set");
          Expect(tick_once() && tick_once()
                     && logged_count("renodx_attila64: sound guard: a mix with a null buffer was skipped "
                                     "(first time since start)")
                            == 1,
                 "sound, D8: the next battle tick says the skip, once");
        }
        if (in && plugin.game_started != nullptr) {
          // D7
          plugin.game_started(&api);
          char started[64];
          std::snprintf(started, sizeof(started), "game started: %zu sites unchanged", code_rows_sites + sound_sites.size());
          Expect(logged_count("renodx_attila64: sound guard: in, game code unchanged") == 1
                     && !Logged("changed after our init") && Logged(started) && !Logged("changed after we patched it"),
                 "sound, D7: game start finds the six ranges unchanged, the five written sites in the unchanged count");
          {
            const std::scoped_lock lock(log_mutex);
            log_lines.clear();
          }
          *at(SOUND_RANGES[3].lo) ^= 1;
          plugin.game_started(&api);
          *at(SOUND_RANGES[3].lo) ^= 1;
          Expect(logged_count("renodx_attila64: sound guard: in, game code at 0x3726170 changed after our "
                              "init (another guard; ranges 0x8): both on")
                         == 1
                     && !Logged("sound guard: in, game code unchanged") && Logged(started)
                     && (plugin.block->rows_changed.load() & SOUND) == 0,
                 "sound, D7: a byte of a range changed after init is said at game start with its address and bit, the "
                 "row stays");
        }
        // D1's control: the same rows with the mix's first byte changed stand aside and fail D1's checks.
        const uintptr_t control_memory = next_code();
        const size_t control_used = near_code_used;
        const auto [control, control_result] = rows_case(L"sound_in_control", WITH_CODE, SOUND_MIX);
        *at(SOUND_MIX) ^= 1;
        Expect(control_result == 0 && !installed(control, control_result, control_memory, control_used)
                   && near_code_used - control_used == CODE_ROWS_BYTES + stubs_bytes + MATHS_SLOTS_BYTES,
               "sound, D1 control: with the mix's first byte changed D1's checks fail, the other rows' memory as it was");
      }
      // D3: the sound guard row alone. Each range's first byte, the mix's last byte and each caller range's byte 17
      // before its field (the last one no site window holds) stand aside; the byte just before each range and the one
      // behind the mix install.
      const auto stands_aside = [&](const wchar_t* folder, uintptr_t changed, size_t range) {
        const size_t used_before = near_code_used;
        const auto [plugin, result] = rows_case(folder, SOUND, changed);
        *at(changed) ^= 1;
        char line[192];
        std::snprintf(line, sizeof(line),
                      "renodx_attila64: sound guard: game code at %#x is not the game's (another guard; ranges %#x): ours "
                      "left out, sites checked only",
                      SOUND_RANGES[range].lo, 1u << range);
        return result == 0 && logged_line(line) && site_lines("applied (game's bytes kept)") == 5
               && plugin.block->rows_applied == SOUND && (plugin.block->rows_refused & SOUND) == 0
               && plugin.block->rows_tried == SOUND
               && Logged("list warm off, sound guard on") && relay_line()[0] == 0 && near_code_used == used_before
               && fields_are_the_games();
      };
      bool first_bytes = true;
      bool seam_bytes = true;
      bool controls_install = true;
      for (size_t range = 0; range < SOUND_RANGES.size(); ++range) {
        const SoundRange& sound_range = SOUND_RANGES[range];
        const std::wstring number = std::to_wstring(range);
        first_bytes = first_bytes && stands_aside((L"sound_aside_first_" + number).c_str(), sound_range.lo, range);
        seam_bytes = seam_bytes
                     && stands_aside((L"sound_aside_seam_" + number).c_str(),
                                     ((sound_range.field == sound_range.hi) ? sound_range.hi - 1
                                                                            : sound_range.field - SITE_MARGIN - 1),
                                     range);
        for (const uintptr_t outside : {uintptr_t{sound_range.lo} - 1, uintptr_t{SOUND_MIX_END}}) {
          if (outside == SOUND_MIX_END && range != 0) continue;
          const size_t used_before = near_code_used;
          const auto [plugin, result] = rows_case((L"sound_aside_control_" + number + ((outside == SOUND_MIX_END) ? L"_end" : L"")).c_str(), SOUND, outside);
          *at(outside) ^= 1;
          controls_install = controls_install && result == 0 && relay_line()[0] != 0 && site_lines("applied") == 5
                             && !Logged("is not the game's (another guard") && plugin.block->rows_applied == SOUND
                             && near_code_used - used_before == SOUND_RELAY_BYTES && !fields_are_the_games();
        }
      }
      Expect(first_bytes, "sound, D3: the first byte of each of the six ranges changed: the stand-aside line with that "
                          "range's address and bit, five sites checked only, the row in, no code memory, no write");
      Expect(seam_bytes, "sound, D3: the mix's last byte and each caller range's byte 17 before its field stand aside");
      Expect(controls_install, "sound, D3 control: the byte just before each range and the byte behind the mix changed: "
                               "the row installs");
      {
        // D5: no code memory at the relay's request, the last one.
        static_assert(CODE_ROWS_REQUESTS < 31);
        const size_t used_before = near_code_used;
        failing_code_calls = uint32_t{1} << CODE_ROWS_REQUESTS;
        const auto [plugin, result] = rows_case(L"sound_no_memory", WITH_CODE);
        Expect(result == 0 && failing_code_calls == 0 && plugin.block->rows_applied == (GAME_CODE | HAND_OVER)
                   && (plugin.block->rows_refused & WITH_CODE) == SOUND && plugin.block->rows_tried == WITH_CODE
                   && site_lines("skipped (NO_MEMORY)") == 5 && relay_line()[0] == 0 && fields_are_the_games()
                   && Logged("list warm off, sound guard off") && !Logged("withdrawn")
                   && near_code_used - used_before == CODE_ROWS_BYTES + stubs_bytes + MATHS_SLOTS_BYTES,
               "sound, D5: no code memory for the relay refuses the row alone (NO_MEMORY), no field written, the "
               "other rows as they were");
        // Control: the request before the relay's refused (the maths slots', which then ask again for less): the
        // sound guard row installs.
        failing_code_calls = uint32_t{1} << (CODE_ROWS_REQUESTS - 1);
        const auto [control, control_result] = rows_case(L"sound_no_memory_control", WITH_CODE);
        Expect(control_result == 0 && failing_code_calls == 0 && (control.block->rows_applied & SOUND) != 0
                   && relay_line()[0] != 0 && site_lines("applied") == 5 && relay_line()[1] == next_code(),
               "sound, D5 control: the request before the relay's refused: the row installs, its relay the last request");
      }
      {
        // D6: the loader refuses the third site's write.
        failing_patch_calls = 0b100;
        const auto [plugin, result] = rows_case(L"sound_write_refused", SOUND);
        Expect(result == 0 && failing_patch_calls == 0 && plugin.block->rows_applied == 0
                   && (plugin.block->rows_refused & SOUND) != 0 && logged_line(site_line(sound_sites[0], "applied"))
                   && logged_line(site_line(sound_sites[1], "applied"))
                   && logged_line(site_line(sound_sites[2], "skipped (WRITE_FAILED)"))
                   && logged_line(site_line(sound_sites[0], "withdrawn (a later site of its row failed)"))
                   && logged_line(site_line(sound_sites[1], "withdrawn (a later site of its row failed)"))
                   && site_lines("skipped (ROW)") == 2 && relay_line()[0] == 0 && fields_are_the_games()
                   && Logged("list warm off, sound guard off"),
               "sound, D6: a write refused at the third site refuses the row, the two written fields the game's again");
        if (plugin.game_started != nullptr) {
          plugin.game_started(&api);
          Expect(!Logged("sound guard: in") && Logged("game started: 0 sites unchanged"),
                 "sound, D6: the refused row has no site in and no line at game start");
        }
        const auto [control, control_result] = rows_case(L"sound_write_control", SOUND);
        Expect(control_result == 0 && control.block->rows_applied == SOUND && !Logged("withdrawn")
                   && !fields_are_the_games() && site_lines("applied") == 5,
               "sound, D6 control: with no refused write the five fields are written and nothing is withdrawn");
      }
      {
        // D9: the byte right behind a site's field changed. No range holds it (each caller range ends with its field),
        // so only the site's own window check refuses: the row is out before its step, which then writes nothing and
        // takes no code memory. Its control is D6's: the same row with nothing changed installs.
        const size_t used_before = near_code_used;
        const uintptr_t behind_field = uintptr_t{sound_sites[0].address} + sound_sites[0].length;
        const auto [plugin, result] = rows_case(L"sound_site_neighbour", SOUND, behind_field);
        *at(behind_field) ^= 1;
        Expect(result == 0 && plugin.block->rows_applied == 0 && (plugin.block->rows_refused & SOUND) != 0
                   && plugin.block->rows_tried == SOUND
                   && logged_count(site_line(sound_sites[0], "skipped (NEIGHBOUR)")) == 1 && site_lines("applied") == 0
                   && relay_line()[0] == 0 && near_code_used == used_before && fields_are_the_games()
                   && !Logged("withdrawn") && !Logged("is not the game's (another guard")
                   && Logged("list warm off, sound guard off"),
               "sound, D9: a changed byte behind a site's field (in its window, in no range) refuses the row at the "
               "site's check: no relay, no code memory, no write, nothing withdrawn");
      }
      {
        // D10: the add-on's value key SoundGuard=0: the row in and tried, its five sites checked only, one line that
        // names the key, no relay, no code memory, no write. Its control is D6's too (no key: the row installs).
        const size_t used_before = near_code_used;
        const auto [plugin, result] = rows_case(L"sound_value_0", SOUND, 0, INI_SOUND_GUARD);
        Expect(result == 0 && plugin.block->rows_applied == SOUND && (plugin.block->rows_refused & SOUND) == 0
                   && plugin.block->rows_tried == SOUND
                   && logged_count("renodx_attila64: sound guard: SoundGuard 0 in [Attila64Plugin.Values], ours left out, "
                                   "sites checked only")
                          == 1
                   && site_lines("applied (game's bytes kept)") == 5 && relay_line()[0] == 0
                   && near_code_used == used_before && fields_are_the_games()
                   && !Logged("is not the game's (another guard") && Logged("list warm off, sound guard on"),
               "sound, D10: the value key SoundGuard=0 leaves the row in with its sites checked only, said in one "
               "line; no relay, no code memory, no write");
        if (plugin.game_started != nullptr) {
          plugin.game_started(&api);
          Expect(!Logged("sound guard: in"), "sound, D10: no relay, so no line of the row at game start");
        }
        // D10b: any other number is on, as no key (the key's sense: only 0 is off).
        const auto [other, other_result] = rows_case(L"sound_value_2", SOUND, 0, INI_SOUND_GUARD, L"2");
        Expect(other_result == 0 && other.block->rows_applied == SOUND && site_lines("applied") == 5
                   && relay_line()[0] != 0 && !fields_are_the_games() && !Logged("SoundGuard 0"),
               "sound, D10b: the value key SoundGuard=2 installs the row as no key does, with no key line");
      }
      {
        // D11: another guard in the sites' own windows (PerfFix 7.7.1 in a real start: every site's field differed).
        // The test's stand-in for such a guard's relay is one byte of executable memory outside the game; nothing
        // here is anyone's code. `branches`: each site's field points at `target`. The row stands aside only for a
        // shape sound_guard.hpp OtherGuardAt knows, with a module named perffix64.dll loaded; else the site's refusal
        // stands. Each site says what was found, in one line.
        auto* other_relay = static_cast<uint8_t*>(api.code_near_game(1));
        *other_relay = 0xc3;
        // Data in a rel32's reach of the sites: committed, never executable.
        uint8_t* no_code = nullptr;
        for (uintptr_t address = (reinterpret_cast<uintptr_t>(other_relay) + 0x1ffff) & ~uintptr_t{0xffff};
             no_code == nullptr && address < reinterpret_cast<uintptr_t>(other_relay) + 0x1000000; address += 0x10000) {
          no_code = static_cast<uint8_t*>(
              VirtualAlloc(reinterpret_cast<void*>(address), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        }
        Expect(no_code != nullptr, "sound, D11: a data page near the game");
        const auto plant_branches = [&](uintptr_t target) {
          for (const Site& site : sound_sites) {
            const auto displacement = static_cast<uint32_t>(target - (uintptr_t{site.address} + site.length));
            std::vector<uint8_t> field(sizeof(displacement));
            std::memcpy(field.data(), &displacement, sizeof(displacement));
            also_written.emplace_back(site.address, field);
          }
        };
        const auto found_lines = [&](const char* found) {
          return std::ranges::count_if(sound_sites, [&](const Site& site) {
            char start[96];
            std::snprintf(start, sizeof(start), "renodx_attila64: sound guard: site %#x is not the game's (window ",
                          site.address);
            const std::shared_lock lock(log_mutex);
            return std::ranges::any_of(log_lines, [&](const std::string& line) {
              return line.starts_with(start) && line.ends_with(found);
            });
          });
        };
        const auto fields_point_at = [&](uintptr_t target) {
          return std::ranges::all_of(sound_sites, [&](const Site& site) {
            int32_t rel32 = 0;
            std::memcpy(&rel32, at(site.address), sizeof(rel32));
            return uintptr_t{site.address} + site.length + rel32 == target;
          });
        };
        const auto refused = [&](const Plugin& plugin, int result, ptrdiff_t unknown_lines, const char* refusal) {
          return result == 0 && plugin.block->rows_applied == 0 && (plugin.block->rows_refused & SOUND) != 0
                 && site_lines(refusal) >= 1 && site_lines("applied (another guard's bytes kept)") == 0
                 && found_lines(": unknown code") == unknown_lines && relay_line()[0] == 0
                 && !Logged("is not the game's (another guard") && Logged("list warm off, sound guard off");
        };
        const auto other_relay_address = reinterpret_cast<uintptr_t>(other_relay);
        {
          // Without a module named perffix64.dll the shape alone is unknown code.
          plant_branches(other_relay_address);
          const auto [plugin, result] = rows_case(L"sound_other_no_module", SOUND);
          Expect(GetModuleHandleW(L"perffix64.dll") == nullptr && refused(plugin, result, 5, "skipped (DIFFERS)")
                     && found_lines("in code outside every module, perffix64 not loaded: unknown code") == 5
                     && fields_point_at(other_relay_address),
                 "sound, D11: branches to a relay outside the game without perffix64.dll: unknown code at each "
                 "site, the row refused, nothing written");
          Expect(std::ranges::all_of(sound_sites,
                                     [&](const Site& site) {
                                       char held_line[96];
                                       const size_t start = std::snprintf(
                                           held_line, sizeof(held_line),
                                           "renodx_attila64: sound guard: site %#x holds ", site.address);
                                       for (size_t byte = 0; byte < site.length; ++byte) {
                                         std::snprintf(held_line + start + (3 * byte),
                                                       sizeof(held_line) - start - (3 * byte), "%02x ",
                                                       at(site.address)[byte]);
                                       }
                                       held_line[start + (3 * site.length) - 1] = '\0';
                                       return logged_count(held_line) == 1;
                                     }),
                 "sound, D11: behind each unknown code line one line of the bytes the site holds");
        }
        {
          // PerfFix known by his mutex alone (no module of that name): init's one answer, so the row stands aside
          // as with his module (the list sort's windows in the same kind of start: sort_others_sort_mutex_only).
          const HANDLE his_mutex = perffix_mutex();
          plant_branches(other_relay_address);
          const auto [plugin, result] = rows_case(L"sound_other_mutex_only", SOUND);
          Expect(his_mutex != nullptr && GetModuleHandleW(L"perffix64.dll") == nullptr && result == 0
                     && site_lines("applied (another guard's bytes kept)") == 5
                     && found_lines("in code outside every module, perffix64 loaded: another guard's") == 5
                     && plugin.block->rows_applied == SOUND && (plugin.block->rows_refused & SOUND) == 0
                     && relay_line()[0] == 0 && fields_point_at(other_relay_address) && !Logged(" holds "),
                 "sound, D11: with PerfFix known by his mutex alone the row stands aside for a relay outside the "
                 "game, as with his module");
          if (his_mutex != nullptr) {
            CloseHandle(his_mutex);
          }
        }
        const std::wstring stand_in_dir = cases_dir + L"\\perffix_stand_in_sound";
        CreateDirectoryW(stand_in_dir.c_str(), nullptr);
        const std::wstring stand_in_path = stand_in_dir + L"\\perffix64.dll";
        Expect(CopyFileW(argv[1], stand_in_path.c_str(), FALSE) != FALSE, "a stand-in for PerfFix's module");
        const HMODULE stand_in = LoadLibraryExW(stand_in_path.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
        Expect(stand_in != nullptr, "sound, D11: the stand-in module loads");
        {
          // Every site's branch goes to the relay: the row stands aside for all five ranges, in one line.
          const size_t used_before = near_code_used;
          plant_branches(other_relay_address);
          const auto [plugin, result] = rows_case(L"sound_other_branches", SOUND);
          char line[192];
          std::snprintf(line, sizeof(line),
                        "renodx_attila64: sound guard: game code at %#x is not the game's (another guard; ranges 0x3e): "
                        "ours left out, sites checked only",
                        SOUND_RANGES[1].lo);
          Expect(result == 0 && logged_count(line) == 1 && site_lines("applied (another guard's bytes kept)") == 5
                     && found_lines("in code outside every module, perffix64 loaded: another guard's") == 5
                     && plugin.block->rows_applied == SOUND && (plugin.block->rows_refused & SOUND) == 0
                     && plugin.block->rows_tried == SOUND && Logged("list warm off, sound guard on")
                     && relay_line()[0] == 0 && near_code_used == used_before && fields_point_at(other_relay_address),
                 "sound, D11: with perffix64.dll loaded and every site's branch at a relay outside the game the row "
                 "stands aside: one line with the five ranges, five sites with another guard's bytes kept, the row "
                 "in, no relay of ours, no code memory, no write");
          Expect(Logged("its branch goes to"), "sound, D11: each site's line names the shape and where it goes");
          if (plugin.game_started != nullptr) {
            plugin.game_started(&api);
            Expect(plugin.block->rows_changed.load() == 0 && !Logged("changed after we patched it")
                       && !Logged("sound guard: in"),
                   "sound, D11: at the game's start the held sites are unchanged and the row has no line");
          }
        }
        {
          // The game's code from a range's start to its branch replaced as one piece: a jmp rel32 at the first
          // range's start, a jmp through the next 8 bytes at the second's, int3 up to each branch's end. The other
          // three sites are the game's.
          std::array<std::vector<uint8_t>, 2> game_ranges;
          for (size_t range = 1; range <= 2; ++range) {
            const SoundRange& sound_range = SOUND_RANGES[range];
            game_ranges[range - 1].assign(at(sound_range.lo), at(sound_range.hi));
            std::vector<uint8_t> piece(sound_range.hi - sound_range.lo, 0xcc);
            if (range == 1) {
              const auto displacement =
                  static_cast<uint32_t>(other_relay_address - (uintptr_t{sound_range.lo} + trampoline::JUMP_BYTES));
              piece[0] = 0xe9;
              std::memcpy(piece.data() + 1, &displacement, sizeof(displacement));
            } else {
              constexpr std::array<uint8_t, 6> JUMP_THROUGH_NEXT_QWORD = {0xff, 0x25, 0x00, 0x00, 0x00, 0x00};
              std::ranges::copy(JUMP_THROUGH_NEXT_QWORD, piece.begin());
              std::memcpy(piece.data() + JUMP_THROUGH_NEXT_QWORD.size(), &other_relay_address,
                          sizeof(other_relay_address));
            }
            also_written.emplace_back(sound_range.lo, piece);
          }
          const auto [plugin, result] = rows_case(L"sound_other_pieces", SOUND);
          char line[192];
          std::snprintf(line, sizeof(line),
                        "renodx_attila64: sound guard: game code at %#x is not the game's (another guard; ranges 0x6): "
                        "ours left out, sites checked only",
                        SOUND_RANGES[1].lo);
          const bool stood_aside =
              result == 0 && logged_count(line) == 1 && site_lines("applied (another guard's bytes kept)") == 2
              && site_lines("applied (game's bytes kept)") == 3
              && found_lines("in code outside every module, perffix64 loaded: another guard's") == 2
              && Logged("a jump at its range's start goes to") && plugin.block->rows_applied == SOUND
              && (plugin.block->rows_refused & SOUND) == 0 && relay_line()[0] == 0;
          for (size_t range = 1; range <= 2; ++range) {
            std::memcpy(at(SOUND_RANGES[range].lo), game_ranges[range - 1].data(), game_ranges[range - 1].size());
          }
          Expect(stood_aside,
                 "sound, D11: a range replaced as one piece behind a jump to a relay outside the game (both jump "
                 "forms): the row stands aside, those two sites with another guard's bytes kept, the others the game's");
        }
        if (stand_in != nullptr) {
          // The jump at a range's start again, by whose memory it goes to. Range 1: to the relay, with the site's own
          // field left the game's (only bytes in front of it differ: the site reads NEIGHBOUR, not DIFFERS). Range 2:
          // into the image of the module named perffix64.dll. Both are another guard's. Then range 2 into another
          // module's image: any DLL's code is not a guard's, the row is refused.
          const SoundRange& first = SOUND_RANGES[1];
          const SoundRange& second = SOUND_RANGES[2];
          const std::vector<uint8_t> first_game(at(first.lo), at(first.hi));
          const std::vector<uint8_t> second_game(at(second.lo), at(second.hi));
          std::vector<uint8_t> first_piece(first.field - first.lo, 0xcc);
          const auto displacement =
              static_cast<uint32_t>(other_relay_address - (uintptr_t{first.lo} + trampoline::JUMP_BYTES));
          first_piece[0] = 0xe9;
          std::memcpy(first_piece.data() + 1, &displacement, sizeof(displacement));
          const auto jump_into = [&](uintptr_t target) {
            std::vector<uint8_t> piece(second.hi - second.lo, 0xcc);
            constexpr std::array<uint8_t, 6> JUMP_THROUGH_NEXT_QWORD = {0xff, 0x25, 0x00, 0x00, 0x00, 0x00};
            std::ranges::copy(JUMP_THROUGH_NEXT_QWORD, piece.begin());
            std::memcpy(piece.data() + JUMP_THROUGH_NEXT_QWORD.size(), &target, sizeof(target));
            also_written.emplace_back(first.lo, first_piece);
            also_written.emplace_back(second.lo, piece);
          };
          jump_into(reinterpret_cast<uintptr_t>(GetProcAddress(stand_in, "attila64_plugin_init")));
          const auto [plugin, result] = rows_case(L"sound_other_images", SOUND);
          const bool stood_aside =
              result == 0 && site_lines("applied (another guard's bytes kept)") == 2
              && site_lines("applied (game's bytes kept)") == 3 && site_lines("skipped (NEIGHBOUR)") == 0
              && found_lines("in code outside every module, perffix64 loaded: another guard's") == 1
              && found_lines("in perffix64.dll, perffix64 loaded: another guard's") == 1
              && Logged("(another guard; ranges 0x6)") && plugin.block->rows_applied == SOUND && relay_line()[0] == 0;
          std::memcpy(at(first.lo), first_game.data(), first_game.size());
          std::memcpy(at(second.lo), second_game.data(), second_game.size());
          Expect(stood_aside,
                 "sound, D11: a jump at a range's start with the site's own field the game's (NEIGHBOUR), and one "
                 "into perffix64.dll's image: both another guard's, the row stands aside");
          jump_into(reinterpret_cast<uintptr_t>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetTickCount")));
          const auto [other_image, other_image_result] = rows_case(L"sound_other_image", SOUND);
          const bool image_refused = refused(other_image, other_image_result, 1, "skipped (DIFFERS)")
                                     && found_lines("perffix64 loaded: another guard's") == 1;
          std::memcpy(at(first.lo), first_game.data(), first_game.size());
          std::memcpy(at(second.lo), second_game.data(), second_game.size());
          Expect(image_refused,
                 "sound, D11: a jump into another module's image is unknown code: the row refused");
        }
        {
          // Unknown code, with the module loaded: a branch into the game itself, a branch to memory that is no code,
          // and a branch to the relay with a byte behind the site changed too.
          plant_branches(uintptr_t{SOUND_MIX} + 1);
          const auto [in_game, in_game_result] = rows_case(L"sound_other_in_game", SOUND);
          Expect(refused(in_game, in_game_result, 5, "skipped (DIFFERS)")
                     && found_lines("in the game, perffix64 loaded: unknown code") == 5,
                 "sound, D11: a branch that stays in the game is unknown code: the row refused");
          plant_branches(reinterpret_cast<uintptr_t>(no_code));
          const auto [no_code_plugin, no_code_result] = rows_case(L"sound_other_no_code", SOUND);
          Expect(refused(no_code_plugin, no_code_result, 5, "skipped (DIFFERS)")
                     && found_lines("in memory that is no code, perffix64 loaded: unknown code") == 5,
                 "sound, D11: a branch to memory that is no code is unknown code: the row refused");
          plant_branches(other_relay_address);
          const uintptr_t behind_field = uintptr_t{sound_sites[0].address} + sound_sites[0].length;
          const auto [behind, behind_result] = rows_case(L"sound_other_behind", SOUND, behind_field);
          *at(behind_field) ^= 1;
          Expect(refused(behind, behind_result, 1, "skipped (DIFFERS)")
                     && found_lines("no branch read to 0 in nothing, perffix64 loaded: unknown code") == 1,
                 "sound, D11: a branch to the relay with a changed byte behind the site is unknown code: the row "
                 "refused");
        }
        if (no_code != nullptr) {
          VirtualFree(no_code, 0, MEM_RELEASE);
        }
        if (stand_in != nullptr) {
          FreeLibrary(stand_in);
        }
      }
    }
    restore_sites();
  }

  // A jump of the test's own in the image.
  const auto write_jump = [&](uintptr_t address, uintptr_t target) {
    *at(address) = 0xe9;
    const auto displacement = static_cast<uint32_t>(target - (address + 5));
    std::memcpy(at(address + 1), &displacement, sizeof(displacement));
  };

  // Where the jump at a written stub's site leads: the placed stub's first byte.
  const auto keyed_code = [&](const Site& site) {
    int32_t to_stub = 0;
    std::memcpy(&to_stub, at(site.address + 1), sizeof(to_stub));
    return uintptr_t{site.address} + trampoline::JUMP_BYTES + to_stub;
  };
  // Whether each jump back of the stub placed at `label`'s site, read from its bytes in memory, leads to the game's code
  // right behind that site.
  const auto jumps_back = [&](SiteLabel label) {
    const Site& site = SITES[label];
    const uintptr_t code = keyed_code(site);
    // The part copy's stub stands for its whole held range.
    const uintptr_t behind = (label == LABEL_PART_COPY_33F2907)
                                 ? std::ranges::find(HELD_RANGES, LABEL_PART_COPY_33F2907, &HeldRange::label)->hi
                                 : uintptr_t{site.address} + site.length;
    return std::ranges::all_of(game_code::STUBS[stub_form][label].exits, [&](const game_code::StubExit& stub_exit) {
      const uintptr_t rel32 = code + stub_exit.rel32_offset;
      int32_t displacement = 0;
      std::memcpy(&displacement, at(rel32), sizeof(displacement));
      return *at(rel32 - 1) == 0xe9
             && rel32 + sizeof(displacement) + displacement == behind;
    });
  };
  std::printf("  the stubs with a key of their own, all on\n");
  {
    write_ini(true, true);
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_HAS_ITEMS, L"1", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FLAG_AHEAD, L"1", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SOLDIERS_AHEAD, L"1", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PART_COPY, L"1", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_BARRICADE_SEARCH, L"1", ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_STEP_AHEAD, L"1", ini_path.c_str());
    const auto [plugin, result] = init_case(L"keyed_stubs", 0);
    const auto is_keyed = [&](const Site& site) {
      const game_code::Stub& stub = game_code::STUBS[stub_form][site.label];
      return stub.key != game_code::STUB_KEY_NONE && !stub.code.empty();
    };
    const bool sites_in = result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE)
                          && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1
                          && row_sites_are("applied", "applied", [&](const Site& site) -> const char* {
                               return is_keyed(site) ? "applied" : nullptr;
                             });
    Expect(sites_in, "keyed stubs: with their keys on every site of theirs is written beside the row's others");
    Expect(sites_in && std::ranges::all_of(SITES, [&](const Site& site) {
             return !is_keyed(site) || (*at(site.address) == 0xe9 && jumps_back(static_cast<SiteLabel>(site.label)));
           }),
           "keyed stubs: each stub jumps back right behind its own site");
    if (sites_in && plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0 && logged_line(started_line(code_sites + KEYED_STUBS)),
             "keyed stubs, game start: every written site and held range is unchanged");
    }
  }

  // The next two cases' test stack. Windows puts a fault's record (some KB) on the stack the code runs on, and the
  // arena lies on this thread's own one, a few bytes above the caller's variables.
  std::vector<uint8_t> fault_stack(0x20000);
  const uintptr_t fault_rsp = (reinterpret_cast<uintptr_t>(fault_stack.data()) + 0x18000) & ~uintptr_t{0xf};

  // The soldier lists' has-items stubs (game_code.hpp HAS_ITEMS_LABELS), written by their key.
  std::printf("  the has-items stubs\n");
  {
    // The entries of the list append and of the lists' merge, whose first bytes another party compares before it turns
    // its own list path on: no site of any row and none of this row's writes may touch them.
    static constexpr std::array<uint32_t, 2> COMPARED_ENTRIES = {0x353dc30, 0x353df40};
    constexpr size_t COMPARED_BYTES = 11;
    std::array<std::array<uint8_t, COMPARED_BYTES>, COMPARED_ENTRIES.size()> entries = {};
    for (size_t index = 0; index < entries.size(); ++index) {
      std::memcpy(entries[index].data(), at(COMPARED_ENTRIES[index]), COMPARED_BYTES);
    }
    Expect(std::ranges::none_of(SITES, [](const Site& site) {
             return std::ranges::any_of(COMPARED_ENTRIES, [&site](uint32_t entry) {
               return site.address < entry + COMPARED_BYTES && entry < site.address + site.length;
             });
           }),
           "has items: no site of any row lies in the first bytes of the lists' append and merge");
    write_ini(true, true);
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_HAS_ITEMS, L"1", ini_path.c_str());
    const auto [plugin, result] = init_case(L"has_items", 0);
    const bool sites_in = std::ranges::all_of(game_code::HAS_ITEMS_LABELS, [&](SiteLabel label) {
      return logged_line(site_line(SITES[label], "applied")) && *at(SITES[label].address) == 0xe9;
    });
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && sites_in
               && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1,
           "has items: with their key the four sites are written, every group in");
    // A stub that jumps back elsewhere is not run: it would run on in the game's code.
    const bool jumps_right = sites_in && std::ranges::all_of(game_code::HAS_ITEMS_LABELS, jumps_back);
    Expect(jumps_right, "has items: each stub jumps back right behind its own site");
    for (size_t index = 0; index < entries.size(); ++index) {
      Expect(std::memcmp(entries[index].data(), at(COMPARED_ENTRIES[index]), COMPARED_BYTES) == 0,
             "has items: the first bytes of the lists' append and merge stay the game's");
    }
    if (sites_in && plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0
                 && logged_line(started_line(code_sites + game_code::HAS_ITEMS_LABELS.size())),
             "has items, game start: the written sites and their held ranges are unchanged");
      const Site& last_site = SITES[game_code::HAS_ITEMS_LABELS.back()];
      Expect(changed_at_start(plugin, GAME_CODE, last_site.address + last_site.length)
                 && logged_line(changed_line(last_site)),
             "has items, game start: a changed byte behind a site is seen");
    }
    // Each site from one state, the game's bytes against ours: the byte after, every register and MXCSR. The flags
    // differ by design (game_code.hpp). On a page that cannot be written our stub passes with the byte at 1 and
    // faults with any other value; the game's store faults with both (the control).
    auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, PAGE_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    void* handler = AddVectoredExceptionHandler(1, ResumeAfterFault);
    constexpr size_t BYTE_AT = 0x7e8;
    constexpr uint64_t LIST_OFFSET = 0x3d0;
    for (size_t index = 0; jumps_right && page != nullptr && index < game_code::HAS_ITEMS_LABELS.size(); ++index) {
      const Site& site = SITES[game_code::HAS_ITEMS_LABELS[index]];
      std::array<uint8_t, SITE_MAX_LENGTH> ours = {};
      std::memcpy(ours.data(), at(site.address), site.length);
      write_jump(site.address + site.length, exit_pad);
      bool same = true;
      bool wrong_seen = true;
      bool pages_right = true;
      for (const uint8_t value : {uint8_t{0}, uint8_t{1}, uint8_t{2}, uint8_t{0x80}, uint8_t{0xff}}) {
        CpuState in;
        for (uint64_t& reg : in.gpr) {
          reg = random();
        }
        const uint64_t list_register = (random() & 0xff) * 0x30;
        in.gpr[RSP] = fault_rsp;
        in.gpr[(index == 1) ? R15 : RBP] = list_register;
        in.gpr[RBX] = reinterpret_cast<uintptr_t>(page) + BYTE_AT - LIST_OFFSET - list_register;
        const auto run_site = [&](const uint8_t* bytes, bool writable, CpuState* out) {
          std::memcpy(at(site.address), bytes, site.length);
          FlushInstructionCache(GetCurrentProcess(), at(site.address), site.length);
          page[BYTE_AT] = value;
          DWORD old_protection = 0;
          VirtualProtect(page, PAGE_BYTES, (writable ? PAGE_READWRITE : PAGE_READONLY), &old_protection);
          fault_seen = false;
          fault_expected = !writable;
          run(site.address, in, out);
          fault_expected = false;
          VirtualProtect(page, PAGE_BYTES, PAGE_READWRITE, &old_protection);
          return page[BYTE_AT];
        };
        CpuState game_out;
        CpuState our_out;
        const uint8_t* game = site.window.data() + SITE_MARGIN;
        const uint8_t game_byte = run_site(game, true, &game_out);
        const uint8_t our_byte = run_site(ours.data(), true, &our_out);
        same = same && game_byte == 1 && our_byte == 1 && game_out.gpr == our_out.gpr && game_out.xmm == our_out.xmm
               && game_out.mxcsr == our_out.mxcsr;
        run_site(ours.data(), false, &our_out);
        pages_right = pages_right && fault_seen == (value != 1);
        run_site(game, false, &game_out);
        pages_right = pages_right && fault_seen;
        // The control: the stub's jne to its store made a jmp to the way back, so nothing is ever stored.
        std::memcpy(at(site.address), ours.data(), site.length);
        uint8_t* const jne = at(keyed_code(site) + site.length);
        const uint8_t opcode = jne[0];
        const uint8_t distance = jne[1];
        jne[0] = 0xeb;
        jne[1] = 0;
        FlushInstructionCache(GetCurrentProcess(), jne, 2);
        wrong_seen = wrong_seen && ((run_site(ours.data(), true, &our_out) == 1) == (value == 1));
        jne[0] = opcode;
        jne[1] = distance;
        FlushInstructionCache(GetCurrentProcess(), jne, 2);
      }
      // The game's bytes behind the site again: a later site's stub that jumped here would not come back.
      std::memcpy(at(site.address + site.length), site.window.data() + SITE_MARGIN + site.length,
                  trampoline::JUMP_BYTES);
      Expect(same, "has items: the byte is 1 after the game's bytes and after ours, every register the same");
      Expect(pages_right, "has items: our stub writes nothing when the byte is 1 already, the game's store always writes");
      Expect(wrong_seen, "has items, control: a stub without its store is seen");
    }
    RemoveVectoredExceptionHandler(handler);
    Expect(page != nullptr, "has items: a page for the byte");
    if (page != nullptr) VirtualFree(page, 0, MEM_RELEASE);
  }

  // The billboard count's prefetch stub (game_code.hpp FLAG_AHEAD), written by its key.
  std::printf("  the billboard count's prefetch stub\n");
  {
    write_ini(true, true);
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FLAG_AHEAD, L"1", ini_path.c_str());
    const auto [plugin, result] = init_case(L"flag_ahead", 0);
    const Site& site = SITES[LABEL_FLAG_AHEAD_32A9B90];
    constexpr uint32_t COUNT_LOAD = 0x32a9b6a;  // mov eax, dword ptr [rbx + 0xb4], in front of the loop
    const bool site_in = logged_line(site_line(site, "applied")) && *at(site.address) == 0xe9;
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0, GAME_CODE) && site_in
               && logged_count(groups_line(GROUP_COUNT, nullptr, REFUSAL_NONE)) == 1,
           "flag ahead: with its key the site is written, every group in");
    if (site_in && plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0 && logged_line(started_line(code_sites + 1)),
             "flag ahead, game start: the written site and its held range are unchanged");
      Expect(changed_at_start(plugin, GAME_CODE, COUNT_LOAD) && logged_line(changed_line(site)),
             "flag ahead, game start: a changed byte of the game's load of the entry count is seen");
    }
    // The game's whole loop from its head to its end, with the site the game's and with ours, from one state: the
    // entries, the objects' flags, the sum and every register but rcx (dead on every way out). The entries end where
    // memory ends, so a read past them faults; the control lets the stub read one entry further.
    constexpr uint32_t LOOP_END = 0x32a9bd4;
    constexpr size_t ENTRY_BYTES = 0x50;
    constexpr size_t MOST_ENTRIES = 100;
    constexpr size_t FLAG_BYTES = 8;  // an object here: one flag byte per view
    constexpr size_t SPAN_BYTES = 3 * PAGE_BYTES;
    static_assert(MOST_ENTRIES * ENTRY_BYTES <= SPAN_BYTES);
    auto* span = static_cast<uint8_t*>(VirtualAlloc(nullptr, SPAN_BYTES + PAGE_BYTES, MEM_RESERVE, PAGE_NOACCESS));
    const bool span_there = span != nullptr && VirtualAlloc(span, SPAN_BYTES, MEM_COMMIT, PAGE_READWRITE) != nullptr;
    Expect(span_there, "flag ahead: memory for the entries");
    const bool jump_right = site_in && jumps_back(LABEL_FLAG_AHEAD_32A9B90);
    Expect(jump_right, "flag ahead: the stub jumps back right behind its site");
    if (jump_right && span_there) {
      std::array<uint8_t, SITE_MAX_LENGTH> ours = {};
      std::memcpy(ours.data(), at(site.address), site.length);
      uint8_t* const code = at(keyed_code(site));
      uint8_t* const limit = code + site.length + 2;
      void* handler = AddVectoredExceptionHandler(1, ResumeAfterFault);
      {
        // Which byte the prefetch names: with its opcode byte 0x0d made 0xb6 it is `movzx ecx, byte ptr [the same
        // address]`, and rcx holds what is there. The stub alone, from the first entries of an array whose objects'
        // flags all differ: the flag, for this view, of the entry FLAG_AHEAD_ENTRIES further on; and from the entry
        // that has none there, rcx as it was.
        constexpr size_t OPCODE = 0x16;
        constexpr uint32_t ENTRIES = game_code::FLAG_AHEAD_ENTRIES + 4;
        static_assert(ENTRIES * FLAG_BYTES <= 0x100);
        std::vector<uint8_t> objects(size_t{ENTRIES} * FLAG_BYTES);
        std::iota(objects.begin(), objects.end(), uint8_t{0});
        std::vector<uint8_t> entries(ENTRIES * ENTRY_BYTES);
        const auto object_of = [](uint32_t entry) { return (ENTRIES - 1 - entry) * FLAG_BYTES; };
        for (uint32_t entry = 0; entry < ENTRIES; ++entry) {
          const uint8_t* object = objects.data() + object_of(entry);
          std::memcpy(entries.data() + (entry * ENTRY_BYTES) + 8, &object, sizeof(object));
        }
        std::array<uint8_t, 0x100> node = {};
        const uint8_t* const first_entry = entries.data();
        std::memcpy(node.data() + 0xb8, &first_entry, sizeof(first_entry));
        const bool is_prefetch = code[OPCODE] == 0x0d;
        code[OPCODE] = 0xb6;
        FlushInstructionCache(GetCurrentProcess(), code + OPCODE, 1);
        write_jump(site.address + site.length, exit_pad);
        bool right_byte = true;
        for (uint32_t entry = 0; entry + game_code::FLAG_AHEAD_ENTRIES <= ENTRIES; ++entry) {
          for (uint64_t view = 0; view < FLAG_BYTES; ++view) {
            CpuState in;
            for (uint64_t& reg : in.gpr) {
              reg = random();
            }
            in.gpr[RAX] = ENTRIES - entry;
            in.gpr[RBX] = reinterpret_cast<uintptr_t>(node.data());
            in.gpr[RSP] = fault_rsp;
            in.gpr[RSI] = (entry * ENTRY_BYTES) + 8;
            in.gpr[R13] = view;
            CpuState out;
            fault_seen = false;
            fault_expected = true;
            run(site.address, in, &out);
            fault_expected = false;
            const uint32_t ahead = entry + game_code::FLAG_AHEAD_ENTRIES;
            const uint64_t expected = ((ahead < ENTRIES) ? (object_of(ahead) + view) : in.gpr[RCX]);
            right_byte = right_byte && !fault_seen && out.gpr[RCX] == expected;
          }
        }
        code[OPCODE] = 0x0d;
        FlushInstructionCache(GetCurrentProcess(), code + OPCODE, 1);
        std::memcpy(at(site.address + site.length), site.window.data() + SITE_MARGIN + site.length,
                    trampoline::JUMP_BYTES);
        Expect(is_prefetch && right_byte,
               "flag ahead: the prefetch names the flag byte of the entry 16 further on, for the same view");
      }
      write_jump(LOOP_END, exit_pad);
      struct LoopResult {
        CpuState out;
        std::vector<uint8_t> entries;
        std::vector<uint8_t> flags;
        uint32_t sum = 0;
      };
      bool same = true;
      bool control_faults = (*limit == game_code::FLAG_AHEAD_ENTRIES);
      for (const uint32_t count : {1u, 2u, 15u, 16u, 17u, 18u, 32u, 33u, static_cast<uint32_t>(MOST_ENTRIES)}) {
        std::vector<uint8_t> first_flags(size_t{count} * FLAG_BYTES);
        std::vector<uint8_t> flags = first_flags;
        std::vector<uint8_t> first_entries(count * ENTRY_BYTES);
        for (uint8_t& byte : first_entries) {
          byte = static_cast<uint8_t>(random());
        }
        for (uint32_t index = 0; index < count; ++index) {
          // The objects in another order than the entries.
          const uint8_t* object = flags.data() + ((size_t{index} * 7 % count) * FLAG_BYTES);
          if (count % 7 == 0) {
            object = flags.data() + (size_t{index} * FLAG_BYTES);
          }
          std::memcpy(first_entries.data() + (index * ENTRY_BYTES) + 8, &object, sizeof(object));
        }
        for (uint8_t& flag : first_flags) {
          flag = static_cast<uint8_t>(random() & 1);
        }
        uint8_t* const entries = span + SPAN_BYTES - first_entries.size();
        std::vector<uint8_t> node(0x100);
        std::memcpy(node.data() + 0xb8, &entries, sizeof(entries));
        uint32_t sum = 0;
        CpuState in;
        for (uint64_t& reg : in.gpr) {
          reg = random();
        }
        in.gpr[RAX] = count;
        in.gpr[RBX] = reinterpret_cast<uintptr_t>(node.data());
        in.gpr[RSP] = fault_rsp;
        in.gpr[RSI] = 8;
        in.gpr[uint8_t{8}] = 1;
        in.gpr[uint8_t{9}] = uint64_t{1} << (random() % 64);
        in.gpr[R13] = random() % FLAG_BYTES;
        in.gpr[R15] = reinterpret_cast<uintptr_t>(&sum);
        const auto run_loop = [&](const uint8_t* bytes) {
          std::memcpy(at(site.address), bytes, site.length);
          FlushInstructionCache(GetCurrentProcess(), at(site.address), site.length);
          std::memcpy(entries, first_entries.data(), first_entries.size());
          std::ranges::copy(first_flags, flags.begin());
          sum = 0;
          LoopResult loop;
          fault_seen = false;
          fault_expected = true;
          run(site.address, in, &loop.out);
          fault_expected = false;
          loop.entries.assign(entries, entries + first_entries.size());
          loop.flags = flags;
          loop.sum = sum;
          loop.out.gpr[RCX] = 0;
          return loop;
        };
        const LoopResult game = run_loop(site.window.data() + SITE_MARGIN);
        same = same && !fault_seen;
        const LoopResult stub = run_loop(ours.data());
        same = same && !fault_seen && game.out.gpr == stub.out.gpr && game.out.xmm == stub.out.xmm
               && game.out.mxcsr == stub.out.mxcsr && game.entries == stub.entries && game.flags == stub.flags
               && game.sum == stub.sum;
        *limit = game_code::FLAG_AHEAD_ENTRIES - 1;
        FlushInstructionCache(GetCurrentProcess(), limit, 1);
        run_loop(ours.data());
        control_faults = control_faults && fault_seen == (count >= game_code::FLAG_AHEAD_ENTRIES);
        *limit = game_code::FLAG_AHEAD_ENTRIES;
        FlushInstructionCache(GetCurrentProcess(), limit, 1);
      }
      RemoveVectoredExceptionHandler(handler);
      Expect(same, "flag ahead: the game's loop and ours leave the same entries, flags, sum and registers, and neither "
                   "reads past the last entry");
      Expect(control_faults, "flag ahead, control: a stub that looks one entry too far reads past the array");
    }
    if (span != nullptr) VirtualFree(span, 0, MEM_RELEASE);
  }

  // The sprite shadows row (pkgb_addendum_s0c.md R01 / B10): its two guards through the built DLL, with the unit LOD
  // row, whose hook stores the guards' switch. The fake loader's hook leaves a jump at the unit LOD site, so that
  // site's bytes are put back before each case as well.
  std::printf("  the sprite shadows row\n");
  {
    const Site& queue_site = SITES[LABEL_SPRITE_SHADOWS];
    const Site& build_site = SITES[LABEL_SHADOW_BUILD];
    const Site& lod_site = SITES[LABEL_UNIT_LOD_ENTRY];
    const HeldRange& queue_range = *std::ranges::find(HELD_RANGES, LABEL_SPRITE_SHADOWS, &HeldRange::label);
    const HeldRange& build_range = *std::ranges::find(HELD_RANGES, LABEL_SHADOW_BUILD, &HeldRange::label);
    constexpr uint32_t SHADOWS = RowBit(ROW_SPRITE_SHADOWS);
    constexpr uint32_t UNIT_LOD = RowBit(ROW_UNIT_LOD);
    constexpr size_t GUARDS_BYTES = (game_code::BLOCK_ALIGNMENT - 1) + game_code::SHADOW_GUARDS.size();
    const auto shadows_case = [&](const wchar_t* folder, bool unit_lod, bool build_wanted, uintptr_t changed) {
      DeleteFileW(ini_path.c_str());
      WritePrivateProfileStringW(INI_SECTION, INI_TWEAKS, L"0", ini_path.c_str());
      // These cases count, refuse and read the fake loader's page (the test key OwnNearCodeArm 0).
      WritePrivateProfileStringW(INI_SECTION, INI_OWN_NEAR_CODE_ARM, L"0", ini_path.c_str());
      for (uint32_t row = 0; row < ROW_COUNT; ++row) {
        if (row == ROW_SPRITE_SHADOWS || (row == ROW_UNIT_LOD && unit_lod)) continue;
        WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[row], L"0", ini_path.c_str());
      }
      if (build_wanted) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SPRITE_SHADOW_BUILD, L"1", ini_path.c_str());
      }
      std::memcpy(at(lod_site.address), lod_site.window.data() + SITE_MARGIN, lod_site.length);
      return init_case(folder, changed);
    };
    // Where a written site's jump leads; the guards' code starts at the queue's.
    const auto jump_target = [&](const Site& site) {
      int32_t displacement = 0;
      std::memcpy(&displacement, at(site.address + 1), sizeof(displacement));
      return static_cast<uintptr_t>(site.address + 5 + displacement);
    };
    // The switch's address as the queue's guard at `guards` holds it: the one value every check of the switch starts
    // from (the builder's guard is compared with it, the line's last value, the byte the runs flip and the hook
    // stores).
    const auto switch_in_queue_guard = [&](uintptr_t guards) {
      uintptr_t address = 0;
      std::memcpy(&address, at(guards + game_code::GUARD_SWITCH_ADDRESS_OFFSET), sizeof(address));
      return address;
    };
    // The guards as the row places them at `guards`: game_code.hpp's bytes, `switch_address` in both guards and each
    // guard's jump leading behind its site; the queue's site a jump to its guard with int3 after it, the builder's a
    // jump to its own or the game's bytes.
    const auto guards_are_in = [&](uintptr_t guards, uintptr_t switch_address, bool build_written) {
      auto code = game_code::SHADOW_GUARDS;
      for (const game_code::Guard& guard : game_code::GUARDS) {
        const Site& site = SITES[guard.label];
        const size_t rel32_offset = size_t{guard.offset} + guard.site_offset + site.length + 1;
        const auto back = static_cast<uint32_t>(site.address + site.length - (guards + rel32_offset + 4));
        std::memcpy(code.data() + rel32_offset, &back, sizeof(back));
        std::memcpy(code.data() + guard.offset + game_code::GUARD_SWITCH_ADDRESS_OFFSET, &switch_address,
                    sizeof(switch_address));
      }
      return guards % game_code::BLOCK_ALIGNMENT == 0 && std::memcmp(at(guards), code.data(), code.size()) == 0
             && *at(queue_site.address) == 0xe9 && *at(queue_site.address + 5) == 0xcc
             && (build_written ? (*at(build_site.address) == 0xe9
                                  && jump_target(build_site) == guards + game_code::GUARD_BUILD_OFFSET)
                               : holds_game_bytes(build_site));
    };
    // The switch is a byte of the copy's own image (where its block is), with a cache line to itself.
    const auto switch_in_plugin_data = [&](uintptr_t switch_address, const Plugin& plugin) {
      MEMORY_BASIC_INFORMATION switch_memory = {};
      MEMORY_BASIC_INFORMATION block_memory = {};
      return VirtualQuery(at(switch_address), &switch_memory, sizeof(switch_memory)) != 0
             && VirtualQuery(plugin.block, &block_memory, sizeof(block_memory)) != 0 && switch_memory.Type == MEM_IMAGE
             && switch_memory.AllocationBase == block_memory.AllocationBase && switch_address % 64 == 0;
    };
    const auto guards_line = [](uintptr_t guards, const char* words, uintptr_t switch_address) {
      char line[160];
      std::snprintf(line, sizeof(line), "renodx_attila64: sprite shadow guards %#zx..%#zx (%s), switch byte at %#zx",
                    guards, guards + game_code::SHADOW_GUARDS.size(), words, switch_address);
      return std::string(line);
    };
    // One call of the unit LOD site as the game calls it, through the DLL's hook. The game's function behind the fake
    // loader's trampoline (16 bytes before the hook's way in) is replaced by `mov rax, rdi; ret`: the table as it came.
    using UnitLodCall = float* (ATTILA64_GAME_CALL*)(float*, void*, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
    const auto unit_lod_call = [&](Block* shared, bool bit, float scale) {
      constexpr std::array<uint8_t, 4> table_back = {0x48, 0x89, 0xf8, 0xc3};
      std::memcpy(at(jump_target(lod_site) - 16), table_back.data(), table_back.size());
      shared->scales[16].store(scale);
      if (bit) {
        shared->scales_active.fetch_or(1u << 16);
      } else {
        shared->scales_active.fetch_and(~(1u << 16));
      }
      std::array<float, 18> table = {};
      table.fill(100.f);
      return reinterpret_cast<UnitLodCall>(uintptr_t{lod_site.address})(table.data(), nullptr, 0, 0, 0, 0) == table.data();
    };
    // One run of `site`'s entry from a random state: rsp at a return address that leads to the capture, the caller's
    // shadow-only byte above it, rdx at readable memory, ecx `state`. With `ours` false the site holds the game's own
    // bytes for the run (the reference: the game's code where it is). The code behind the site ends at the capture.
    struct EntryRun {
      CpuState in;
      CpuState out;
      Arena before;
      Arena after;
    };
    const auto entry_run = [&](const Site& site, bool ours, uint64_t seed, uint8_t shadow_only, uint64_t state) {
      std::mt19937_64 generator(seed);
      EntryRun entry = {.in = random_state_from(&generator)};
      for (uint8_t& byte : arena.bytes) {
        byte = static_cast<uint8_t>(generator());
      }
      std::memcpy(arena.bytes.data() + ARENA_RSP, &capture, sizeof(capture));
      arena.bytes[ARENA_RSP + 0x10] = shadow_only;
      entry.in.gpr[RSP] = arena_at(ARENA_RSP);
      entry.in.gpr[2] = arena_at(ARENA_INPUT);
      entry.in.gpr[1] = state;
      // The thunk's own push of the flags below rsp.
      std::memcpy(arena.bytes.data() + ARENA_RSP - 8, &entry.in.flags, sizeof(entry.in.flags));
      entry.before = arena;
      std::array<uint8_t, SITE_MAX_LENGTH> written = {};
      std::memcpy(written.data(), at(site.address), site.length);
      if (!ours) {
        std::memcpy(at(site.address), site.window.data() + SITE_MARGIN, site.length);
      }
      run(site.address, entry.in, &entry.out);
      std::memcpy(at(site.address), written.data(), site.length);
      entry.after = arena;
      return entry;
    };
    // The entry returned at once: every register as it came but rsp past the return address, the memory untouched.
    // `through_guard`: but for the 8 bytes below the entry's rsp (the callee's; the thunk's flags lay there), which
    // hold the entry's rax: the guard's push, so its push and pop ran. Without it (the game's bytes) nothing changed.
    const auto returned = [&](const EntryRun& entry, bool through_guard) {
      CpuState expected = entry.in;
      expected.gpr[RSP] += 8;
      Arena memory = entry.before;
      if (through_guard) {
        std::memcpy(memory.bytes.data() + ARENA_RSP - 8, &entry.in.gpr[0], sizeof(entry.in.gpr[0]));
      }
      return difference(expected, entry.out, 0) == nullptr && entry.after == memory;
    };
    // The same run through the guard and through the game's own bytes: the same state (the flags apart, which the
    // guard's compares set and an entry does not keep) and memory. The game's entry pushes, so it never "returned".
    const auto as_the_game = [&](const Site& site, uint64_t seed, uint8_t shadow_only, uint64_t state) {
      const EntryRun ours = entry_run(site, true, seed, shadow_only, state);
      const EntryRun game = entry_run(site, false, seed, shadow_only, state);
      return difference(ours.out, game.out, 0) == nullptr && ours.after == game.after && !returned(game, false)
             && game.out.gpr[RSP] < game.in.gpr[RSP];
    };
    // The code behind each site ends the run; the game's bytes come back with the next case.
    const auto end_behind = [&](const Site& site) { write_jump(site.address + site.length, exit_pad); };
    constexpr std::array<uint8_t, 4> SHADOW_ONLY_BYTES = {0x00, 0x01, 0x80, 0xff};
    constexpr std::array<uint64_t, 7> BUILD_STATES = {0, 1, 2, 3, 4, 0xdeadbeef00000003, 0x300000000};

    {
      const size_t used_before = near_code_used;
      const auto [plugin, result] = shadows_case(L"shadows_default", true, false, 0);
      const uintptr_t guards = jump_target(queue_site);
      const uintptr_t switch_address = switch_in_queue_guard(guards);
      auto* guard_switch = at(switch_address);
      Expect(result == 0 && plugin.block != nullptr && plugin.block->rows_applied == (UNIT_LOD | SHADOWS)
                 && (plugin.block->rows_refused & (UNIT_LOD | SHADOWS)) == 0
                 && plugin.block->rows_tried == (UNIT_LOD | SHADOWS)
                 && logged_line(site_line(queue_site, "applied"))
                 && logged_line(site_line(build_site, "checked (SpriteShadowBuild not 1)"))
                 && logged_line(guards_line(guards, "queue", switch_address))
                 && Logged("contact split off, sprite shadows on"),
             "shadows: in by default with the unit lod row, the queue's site applied, the builder's only checked");
      Expect(guards_are_in(guards, switch_address, false) && *guard_switch == 0
                 && near_code_used - used_before == LOADER_HOOK_BYTES + GUARDS_BYTES,
             "shadows: the guards on a cache line of their own, each jump behind its site, the switch 0, the builder's "
             "site the game's");
      Expect(plugin.block != nullptr && switch_in_plugin_data(switch_address, plugin),
             "shadows: both guards read one switch, a byte of the plugin's own data on a cache line of its own");
      if (plugin.game_started != nullptr && plugin.block != nullptr) {
        plugin.game_started(&api);
        Expect(plugin.block->rows_changed.load() == 0 && Logged("game started: 2 sites unchanged")
                   && !Logged("changed after we patched it"),
               "shadows, game start: the two written sites and both held ranges are unchanged");
        Expect(changed_at_start(plugin, SHADOWS, queue_range.hi - 1) && logged_line(changed_line(queue_site)),
               "shadows, game start: a changed byte of the queue's held range is seen");
        Expect(changed_at_start(plugin, SHADOWS, build_site.address) && logged_line(changed_line(build_site)),
               "shadows, game start: a changed byte of the builder's site, which is not written, is seen");

        // The switch through the DLL's unit LOD hook. The row is in rows_changed from the two changes above: off,
        // whatever entry 16 says, also when it was on before.
        *guard_switch = 1;
        Expect((plugin.block->rows_changed.load() & SHADOWS) != 0 && unit_lod_call(plugin.block, true, 0.f)
                   && *guard_switch == 0 && unit_lod_call(plugin.block, true, 0.f) && *guard_switch == 0,
               "switch: the row changed after init, off with entry 16 scaled to 0");
        *guard_switch = 1;
        Expect(unit_lod_call(plugin.block, false, 1.f) && *guard_switch == 0,
               "switch: the row changed after init, off on the hook's neutral path too");
        plugin.block->rows_changed.store(0);
        // Without a change: on only with entry 16's bit and its scale at 0.
        Expect(unit_lod_call(plugin.block, false, 1.f) && *guard_switch == 0, "switch: neutral, off");
        Expect(unit_lod_call(plugin.block, true, 0.f) && *guard_switch == 1,
               "switch: entry 16 scaled to 0 with its bit, on");
        Expect(unit_lod_call(plugin.block, true, 0.5f) && *guard_switch == 0,
               "switch: entry 16 scaled but not to 0, off");
        Expect(unit_lod_call(plugin.block, true, 0.f) && *guard_switch == 1
                   && unit_lod_call(plugin.block, false, 0.f) && *guard_switch == 0,
               "switch: 0 without its bit, off (the hook's neutral path stores it too)");
        plugin.block->scales[16].store(1.f);

        // The queue's guard.
        end_behind(queue_site);
        bool passes = true;
        bool returns = true;
        bool control = true;
        for (uint64_t seed = 1; seed <= 2000; ++seed) {
          const uint8_t shadow_only = SHADOW_ONLY_BYTES[seed % SHADOW_ONLY_BYTES.size()];
          *guard_switch = 0;
          passes = passes && as_the_game(queue_site, seed, shadow_only, seed);
          *guard_switch = 1;
          if (shadow_only == 0) {
            passes = passes && as_the_game(queue_site, seed, shadow_only, seed);
          } else {
            returns = returns && returned(entry_run(queue_site, true, seed, shadow_only, seed), true);
            // Without the guard (the game's bytes at the site) the same call goes on into the queue.
            control = control && !returned(entry_run(queue_site, false, seed, shadow_only, seed), false);
          }
        }
        *guard_switch = 0;
        Expect(passes, "queue guard: switch off, or a main-view sprite (byte 0): the game's entry, state and memory");
        Expect(returns, "queue guard: switch on and a shadow-only sprite: returned, every register and the memory kept "
                        "(below the entry's rsp: the guard's pushed rax)");
        Expect(control, "control: with the game's bytes at the site the shadow-only sprite is queued");
      }
    }
    {
      const size_t used_before = near_code_used;
      const auto [plugin, result] = shadows_case(L"shadows_build", true, true, 0);
      const uintptr_t guards = jump_target(queue_site);
      const uintptr_t switch_address = switch_in_queue_guard(guards);
      auto* guard_switch = at(switch_address);
      Expect(result == 0 && plugin.block != nullptr && plugin.block->rows_applied == (UNIT_LOD | SHADOWS)
                 && (plugin.block->rows_refused & (UNIT_LOD | SHADOWS)) == 0
                 && logged_line(site_line(queue_site, "applied"))
                 && logged_line(site_line(build_site, "applied"))
                 && logged_line(guards_line(guards, "queue, builder", switch_address))
                 && guards_are_in(guards, switch_address, true) && switch_in_plugin_data(switch_address, plugin)
                 && *guard_switch == 0 && near_code_used - used_before == LOADER_HOOK_BYTES + GUARDS_BYTES,
             "shadows: with SpriteShadowBuild=1 the builder's site is written too");
      if (plugin.game_started != nullptr && plugin.block != nullptr) {
        plugin.game_started(&api);
        Expect(plugin.block->rows_changed.load() == 0 && Logged("game started: 3 sites unchanged"),
               "shadows, game start: three written sites unchanged");
        Expect(unit_lod_call(plugin.block, true, 0.f) && *guard_switch == 1, "switch: on through this copy's hook");
        end_behind(queue_site);
        end_behind(build_site);
        bool passes = true;
        bool returns = true;
        bool control = true;
        for (uint64_t seed = 1; seed <= 2000; ++seed) {
          const uint64_t state = BUILD_STATES[seed % BUILD_STATES.size()];
          const bool shadow_pass = (static_cast<uint32_t>(state) == 3);
          *guard_switch = 0;
          passes = passes && as_the_game(build_site, seed, 0, state);
          *guard_switch = 1;
          if (shadow_pass) {
            returns = returns && returned(entry_run(build_site, true, seed, 0, state), true);
            control = control && !returned(entry_run(build_site, false, seed, 0, state), false);
          } else {
            passes = passes && as_the_game(build_site, seed, 0, state);
          }
          // The queue's guard beside it reads the same switch.
          returns = returns && returned(entry_run(queue_site, true, seed, 1, state), true);
        }
        *guard_switch = 0;
        Expect(passes, "builder guard: switch off, or a state other than 3: the game's entry, state and memory");
        Expect(returns, "builder guard: switch on and state 3 (ecx, the low half): returned, everything kept");
        Expect(control, "control: with the game's bytes at the site the shadow pass builds");
      }
    }
    {
      // Code memory the loader mapped without write access: the guards are opened for the copy and closed again, and
      // nothing of the row needs them writable afterwards (their switch is plugin data). The unit LOD hook's 32 bytes
      // end a page (the fake loader writes them itself), so the guards start the next one, read-only here.
      constexpr size_t PAGE = 0x1000;
      api.code_near_game((PAGE - LOADER_HOOK_BYTES - (next_code() % PAGE)) % PAGE);
      const uintptr_t guards = next_code() + LOADER_HOOK_BYTES;
      DWORD before = 0;
      VirtualProtect(at(guards), GUARDS_BYTES, PAGE_EXECUTE_READ, &before);
      const auto [plugin, result] = shadows_case(L"shadows_read_only", true, false, 0);
      const uintptr_t switch_address = switch_in_queue_guard(guards);
      MEMORY_BASIC_INFORMATION page = {};
      const bool row_in = result == 0 && plugin.block != nullptr && plugin.block->rows_applied == (UNIT_LOD | SHADOWS)
                          && guards % PAGE == 0 && jump_target(queue_site) == guards;
      Expect(row_in && guards_are_in(guards, switch_address, false)
                 && VirtualQuery(at(guards), &page, sizeof(page)) != 0 && page.Protect == PAGE_EXECUTE_READ
                 && !Logged("stays writable"),
             "shadows: code memory without write access: the guards are in, the access as it was");
      if (row_in) {
        end_behind(queue_site);
        Expect(unit_lod_call(plugin.block, true, 0.f) && *at(switch_address) == 1
                   && returned(entry_run(queue_site, true, 1, 0x01, 1), true)
                   && VirtualQuery(at(guards), &page, sizeof(page)) != 0 && page.Protect == PAGE_EXECUTE_READ,
               "shadows: with the guards read-only the hook stores the switch and the queue's guard reads it");
        *at(switch_address) = 0;
      }
      // The fake loader's next hook writes its code into this page.
      VirtualProtect(at(guards), GUARDS_BYTES, before, &before);
    }
    // Refusals: both sites' words, the row refused and still tried, nothing written, `code_bytes` of code memory.
    const auto shadows_refused = [&](const wchar_t* folder, bool unit_lod, bool build_wanted, uintptr_t changed,
                                     const char* queue_words, const char* build_words, size_t code_bytes) {
      const size_t used_before = near_code_used;
      const auto [plugin, result] = shadows_case(folder, unit_lod, build_wanted, changed);
      if (changed != 0) {
        *at(changed) ^= 1;
      }
      return result == 0 && plugin.block != nullptr && plugin.block->rows_applied == (unit_lod ? UNIT_LOD : 0)
             && (plugin.block->rows_refused & (UNIT_LOD | SHADOWS)) == (SHADOWS | (unit_lod ? 0 : UNIT_LOD))
             && plugin.block->rows_tried == (SHADOWS | (unit_lod ? UNIT_LOD : 0))
             && logged_line(site_line(queue_site, queue_words)) && logged_line(site_line(build_site, build_words))
             && Logged("sprite shadows off") && !Logged("sprite shadow guards") && holds_game_bytes(queue_site)
             && holds_game_bytes(build_site) && near_code_used - used_before == code_bytes;
    };
    Expect(shadows_refused(L"shadows_queue_changed", true, false, queue_range.hi - 1, "skipped (HELD)", "skipped (HELD)",
                           LOADER_HOOK_BYTES),
           "shadows: a changed byte of the queue's held range refuses the row");
    Expect(shadows_refused(L"shadows_build_changed", true, false, build_range.hi - 1, "skipped (HELD)", "skipped (HELD)",
                           LOADER_HOOK_BYTES),
           "shadows: a changed byte of the builder's held range refuses the row, its site unwritten or not");
    Expect(shadows_refused(L"shadows_site_changed", true, false, queue_site.address, "skipped (DIFFERS)", "skipped (HELD)",
                           LOADER_HOOK_BYTES),
           "shadows: a changed byte of the queue's site refuses it as its own, and the row");
    Expect(shadows_refused(L"shadows_no_unit_lod", false, false, 0, "skipped (ROW)", "skipped (ROW)", 0)
               && Logged("sprite shadows: the unit lod row is not in"),
           "shadows: without the unit lod row, whose hook stores the switch, the row stays out and takes no memory");
    failing_code_calls = 2;
    Expect(shadows_refused(L"shadows_no_memory", true, false, 0, "skipped (NO_MEMORY)", "skipped (NO_MEMORY)",
                           LOADER_HOOK_BYTES)
               && failing_code_calls == 0,
           "shadows: no code memory left for the guards: refused");
    failing_patch_calls = 1;
    Expect(shadows_refused(L"shadows_patch_refused", true, true, 0, "skipped (WRITE_FAILED)", "skipped (ROW)",
                           LOADER_HOOK_BYTES + GUARDS_BYTES)
               && failing_patch_calls == 0 && !Logged("withdrawn"),
           "shadows: the loader refuses the queue's site: refused, the builder's site not tried");
    failing_patch_calls = 2;
    Expect(shadows_refused(L"shadows_build_refused", true, true, 0, "applied", "skipped (WRITE_FAILED)",
                           LOADER_HOOK_BYTES + GUARDS_BYTES)
               && failing_patch_calls == 0 && logged_line(site_line(queue_site, "withdrawn (a later site of its row failed)")),
           "shadows: the loader refuses the builder's site: the queue's site comes out again");
    std::memcpy(at(lod_site.address), lod_site.window.data() + SITE_MARGIN, lod_site.length);
  }

  // The sprite rows' stub for its runs, in each form this machine can run (a sprite mutant's form alone): as one more
  // init placed it (SSE2 with the value key GameCodeAvx2 = 0, AVX2 with the test arm
  // SpriteRowsAvx512Arm = 0, AVX-512 with every key's default), its bytes and jumps and its words in the stubs' line
  // once more, entered through the game's own bytes. The copies stay loaded and each form's stub stays where its
  // site's jump led, so a form's runs put that jump back in the site.
  const std::array<bool, game_code::STUB_FORM_COUNT> forms_here = {true, avx2_here, avx512_here};
  std::vector<game_code::StubForm> run_forms;
  for (const game_code::StubForm form :
       {game_code::STUB_FORM_SSE2, game_code::STUB_FORM_AVX2, game_code::STUB_FORM_AVX512}) {
    if (!forms_here[form]) {
      std::printf("  the sprite rows: %s form not run (the CPU or Windows is without it)\n", STUB_FORM_WORDS[form]);
    } else if (sprite_mutant == nullptr || sprite_mutant->form == form) {
      run_forms.push_back(form);
    }
  }
  if (run_forms.empty()) {
    std::printf("FAIL: mutant %ls is of the %s stub, which this machine cannot run\n", argv[4],
                STUB_FORM_WORDS[sprite_mutant->form]);
    return 1;
  }
  constexpr std::array<const wchar_t*, game_code::STUB_FORM_COUNT> ROWS_FOLDERS = {L"game_code_rows_sse2",
                                                                                   L"game_code_rows_avx2",
                                                                                   L"game_code_rows_avx512"};
  std::array<std::array<uint8_t, 6>, game_code::STUB_FORM_COUNT> site_jumps = {};
  // Where each form's stub lies: where its site's jump leads.
  std::array<uintptr_t, game_code::STUB_FORM_COUNT> stub_addresses = {};
  bool rows_in = true;
  for (const game_code::StubForm form : run_forms) {
    write_ini(true, true);
    if (form == game_code::STUB_FORM_SSE2) {
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_GAME_CODE_AVX2, L"0", ini_path.c_str());
    } else if (form == game_code::STUB_FORM_AVX2) {
      WritePrivateProfileStringW(INI_SECTION, INI_SPRITE_ROWS_AVX512_ARM, L"0", ini_path.c_str());
    }
    stub_form = form;
    const auto [rows_plugin, rows_result] = init_case(ROWS_FOLDERS[form], 0);
    std::memcpy(site_jumps[form].data(), at(ROWS_SITE.address), site_jumps[form].size());
    int32_t to_stubs = 0;
    std::memcpy(&to_stubs, site_jumps[form].data() + 1, sizeof(to_stubs));
    const uintptr_t stubs = uintptr_t{ROWS_SITE.address} + trampoline::JUMP_BYTES + to_stubs;
    stub_addresses[form] = stubs;
    rows_in = rows_in && rows_result == 0 && rows_are(rows_plugin, GAME_CODE, 0, GAME_CODE) && rows_stub_is_in(stubs)
              && logged_line(stubs_line(stubs))
              && std::equal(ROWS_SCRATCH_STORE.begin(), ROWS_SCRATCH_STORE.end(), at(SPRITE_ROWS_FALLBACK));
    if (!rows_in || sprite_mutant == nullptr) continue;
    uint8_t* const replaced = at(stubs + sprite_mutant->offset);
    rows_in = (std::memcmp(replaced, sprite_mutant->original.data(), sprite_mutant->size) == 0);
    std::memcpy(replaced, sprite_mutant->bytes.data(), sprite_mutant->size);
    FlushInstructionCache(GetCurrentProcess(), replaced, sprite_mutant->size);
    std::printf("  mutant %s is in\n", sprite_mutant->name);
  }
  stub_form = machine_form;
  DeleteFileW(ini_path.c_str());
  Expect(rows_in, "each form's sprite rows' stub is in for its runs: its bytes, its jumps and its stubs' line, the "
                  "game's next instruction as it was read");
  if (!rows_in) {
    std::printf("FAIL: %d checks, %d failure(s)\n", checks, failures);
    return failures;
  }
  // The site's jump of the form whose runs are on.
  std::array<uint8_t, 6> site_jump = {};
  // From here on the image holds three jumps of the test's own (so no game start is asked of a copy again): the
  // game's instruction after the site goes through the mark's pad, so that a run tells which way the stub took, and
  // the code ends at a jump to the thunk's way on: after the region for one row, at the loop's end for the loop.
  std::array<uint8_t, 5> region_end_bytes = {};
  std::array<uint8_t, 5> loop_end_bytes = {};
  std::memcpy(region_end_bytes.data(), at(ROWS_REGION_END), region_end_bytes.size());
  std::memcpy(loop_end_bytes.data(), at(ROWS_LOOP_END), loop_end_bytes.size());
  write_jump(SPRITE_ROWS_FALLBACK, fallback_pad);
  write_jump(ROWS_REGION_END, exit_pad);
  // The site as the game has it (the reference of the whole-state runs: the game's own code where it is) or ours.
  const auto put_site = [&](const uint8_t* bytes) { std::memcpy(at(ROWS_SITE.address), bytes, ROWS_SITE.length); };

  // Where a lane's own float is (a product's: the factor it does not share).
  const auto lane_source = [&](const Lane& lane, uintptr_t rsp, uintptr_t r13, uintptr_t r15) {
    switch (lane.base) {
      case BASE_R13:     return at(r13 + lane.offset);
      case BASE_R15:     return at(r15 + lane.offset);
      case BASE_PRODUCT: return at(rsp + ((lane.offset == SHARED_FACTOR) ? lane.second : lane.offset));
      default:           return at(rsp + lane.offset);
    }
  };
  // The 20 words of the row state `in` by the lane table and the reference half. A product's factors are multiplied
  // here in the host's rounding, which is the game's only for a factor of 1.0f or a NaN beside a number.
  const auto expected_words = [&](const CpuState& in) {
    std::array<uint16_t, ROW_WORDS> words = {};
    for (size_t index = 0; index < ROW_WORDS; ++index) {
      const Lane& lane = LANES[index];
      if (lane.base == BASE_ZERO) continue;
      uint32_t x = 0;
      if (lane.base == BASE_PRODUCT) {
        x = static_cast<uint32_t>(_mm_cvtsi128_si32(_mm_castps_si128(
            _mm_mul_ss(_mm_load_ss(reinterpret_cast<const float*>(at(in.gpr[RSP] + lane.offset))),
                       _mm_load_ss(reinterpret_cast<const float*>(at(in.gpr[RSP] + lane.second)))))));
      } else {
        std::memcpy(&x, lane_source(lane, in.gpr[RSP], in.gpr[R13], in.gpr[R15]), sizeof(x));
      }
      words[index] = static_cast<uint16_t>(reinterpret_cast<HalfCall>(reference_half)(&x));
    }
    return words;
  };
  // The row state `in` through the game's entry: the row's 20 words (filled with another value first) are the expected.
  const auto row_words_right = [&](const CpuState& in) {
    std::memset(at(in.gpr[RBX] + ROW_WORDS_OFFSET), 0xa5, 2 * ROW_WORDS);
    const std::array<uint16_t, ROW_WORDS> expected = expected_words(in);
    CpuState out;
    run(ROWS_REGION, in, &out);
    return std::memcmp(at(in.gpr[RBX] + ROW_WORDS_OFFSET), expected.data(), sizeof(expected)) == 0;
  };
  // A row state with 1.0f in every float of the memory.
  const auto ones_row_state = [&] {
    const CpuState in = row_state();
    for (size_t offset = 0; offset < arena.bytes.size(); offset += sizeof(FLOAT_ONE)) {
      std::memcpy(arena.bytes.data() + offset, &FLOAT_ONE, sizeof(FLOAT_ONE));
    }
    return in;
  };

  // One row state through the game's own code where it is (the site the game's) and through the site's jump, both
  // entered at `entry` from the same memory: what differs, or nullptr. Equal: the whole memory, the registers the
  // game's loop keeps (rbx, rsp, rbp, r12-r15) and MXCSR. The slot below rsp holds the game's last return address
  // after its code; the stub's own path writes none there, so it still holds the thunk's flags.
  const auto row_differs = [&](const CpuState& in, uintptr_t entry, bool* fell_back) -> const char* {
    const Arena before = arena;
    put_site(ROWS_SITE.window.data() + SITE_MARGIN);
    CpuState game;
    run(entry, in, &game);
    const Arena game_arena = arena;
    arena = before;
    put_site(site_jump.data());
    CpuState ours;
    run(entry, in, &ours);
    *fell_back = fallback_taken();
    const size_t slot = static_cast<size_t>(in.gpr[RSP] - 8 - arena_at(0));
    if (!*fell_back) {
      if (std::memcmp(arena.bytes.data() + slot, &in.flags, sizeof(in.flags)) != 0) return "the slot below rsp";
      std::memcpy(arena.bytes.data() + slot, game_arena.bytes.data() + slot, sizeof(in.flags));
    }
    if (!(arena == game_arena)) return "the memory";
    for (const uint8_t number : {RBX, RSP, RBP, uint8_t{12}, R13, uint8_t{14}, R15}) {
      if (game.gpr[number] != ours.gpr[number]) return "a register the game keeps";
    }
    return ((game.mxcsr != ours.mxcsr) ? "MXCSR" : nullptr);
  };

  // MXCSR for mode 0..15: rounding x flush to zero x denormals are zero; every exception masked, the sticky flags any.
  const auto mxcsr_mode = [&](uint32_t mode) {
    return MXCSR_DEFAULT | ((mode & 3) << 13) | (((mode & 4) != 0) ? 0x8000u : 0u) | (((mode & 8) != 0) ? 0x40u : 0u)
           | (static_cast<uint32_t>(random()) & 0x3f);
  };
  std::uniform_real_distribution<float> position(-1000.f, 1000.f);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  // A float as a sprite's row holds them: a position, a value in 0..1, or zero.
  const auto realistic_float = [&] {
    const uint64_t kind = random() % 6;
    return ((kind == 0) ? 0.f : ((kind < 3) ? unit(random) : position(random)));
  };
  // C-Y, the harness first: a run of no code gives the 16 upper halves back, and one byte of one of them flipped
  // going in is seen. Then the reference of the forms' cases below: the game's own region leaves them as they came.
  YmmUppers uppers_in;
  for (std::array<uint8_t, 16>& upper : uppers_in) {
    for (uint8_t& byte : upper) {
      byte = static_cast<uint8_t>(1 + (random() % 255));
    }
  }
  if (avx2_here) {
    CpuState in = random_state();
    in.gpr[RSP] = arena_at(ARENA_RSP);
    Expect(run_uppers(ymm_capture, in, uppers_in) == uppers_in,
           "C-Y harness: a run of no code gives back the upper halves of ymm0-15");
    YmmUppers flipped = uppers_in;
    flipped[random() % 16][random() % 16] ^= 0x80;
    const YmmUppers flipped_out = run_uppers(ymm_capture, in, flipped);
    Expect(flipped_out == flipped && flipped_out != uppers_in,
           "C-Y harness control: one byte of an upper half flipped going in is a difference");
    put_site(ROWS_SITE.window.data() + SITE_MARGIN);
    Expect(run_uppers(ROWS_REGION, ones_row_state(), uppers_in) == uppers_in,
           "C-Y: the game's region leaves the upper halves of ymm0-15 as they came");
  }

  for (const game_code::StubForm form : run_forms) {
    site_jump = site_jumps[form];
    put_site(site_jump.data());
    std::printf("  the sprite rows (%s): words, class edges\n", STUB_FORM_WORDS[form]);
    {
      // Each word at its place: a different float in every lane (2.0f, 3.0f, ..; a product's own factor, the shared one
      // 1.0f). The lane table itself first, against the game's region; then the stub, on its own path.
      const CpuState in = ones_row_state();
      for (size_t index = 0; index < ROW_WORDS; ++index) {
        const auto value = static_cast<float>(index + 2);
        std::memcpy(lane_source(LANES[index], in.gpr[RSP], in.gpr[R13], in.gpr[R15]), &value, sizeof(value));
      }
      const std::array<uint16_t, ROW_WORDS> expected = expected_words(in);
      CpuState out;
      run(reinterpret_cast<uintptr_t>(reference_rows), in, &out);
      bool distinct = true;
      for (size_t index = 0; index < ROW_WORDS; ++index) {
        distinct = distinct && std::ranges::count(expected, expected[index]) == 1;
      }
      Expect(distinct
                 && std::memcmp(arena.bytes.data() + ARENA_ROW + ROW_WORDS_OFFSET, expected.data(), sizeof(expected)) == 0,
             "the lane table: the game's region writes each lane's half at its word, 20 different ones");
      Expect(row_words_right(in) && !fallback_taken(),
             "the sprite rows' stub writes each lane's half at its word, on its own path");
    }
    {
      // Every class edge, with either sign, alone in every lane (the others 1.0f): the words, and the way the stub
      // took: the game's code exactly for a denormal half.
      const CpuState in = ones_row_state();
      bool words_right = true;
      bool ways_right = true;
      for (const Lane& lane : LANES) {
        if (lane.base == BASE_ZERO) continue;
        uint8_t* source = lane_source(lane, in.gpr[RSP], in.gpr[R13], in.gpr[R15]);
        for (const uint32_t edge : CLASS_EDGES) {
          for (const uint32_t sign : {0u, 0x80000000u}) {
            const uint32_t x = edge | sign;
            std::memcpy(source, &x, sizeof(x));
            // The run first: the way it took is read after it.
            const bool words = row_words_right(in);
            words_right = words_right && words;
            ways_right = ways_right && fallback_taken() == (edge >= DENORMAL_HALF_FIRST && edge < NORMAL_HALF_FIRST);
          }
        }
        std::memcpy(source, &FLOAT_ONE, sizeof(FLOAT_ONE));
      }
      // And 10^4 random denormal halves, either sign, each alone in a lane.
      for (int iteration = 0; iteration < 10000; ++iteration) {
        const Lane& lane = LANES[(ZERO_LANE + 1 + (random() % (ROW_WORDS - 1))) % ROW_WORDS];
        uint8_t* source = lane_source(lane, in.gpr[RSP], in.gpr[R13], in.gpr[R15]);
        const uint32_t x = (DENORMAL_HALF_FIRST + static_cast<uint32_t>(random() % (NORMAL_HALF_FIRST - DENORMAL_HALF_FIRST)))
                           | (static_cast<uint32_t>(random()) << 31);
        std::memcpy(source, &x, sizeof(x));
        const bool words = row_words_right(in);
        words_right = words_right && words;
        ways_right = ways_right && fallback_taken();
        std::memcpy(source, &FLOAT_ONE, sizeof(FLOAT_ONE));
      }
      Expect(words_right, "the sprite rows' stub: every class edge alone in every lane gives the game's words");
      Expect(ways_right, "the sprite rows' stub: the game's code does the row exactly when a lane holds a denormal half");
    }

    std::printf("  the sprite rows (%s): whole states, overlaps, page ends, the loop\n", STUB_FORM_WORDS[form]);
    {
      // 10^6 frames, random ones (any bits) and frames of class edges in turn, under all 16 MXCSR modes.
      const char* differs = nullptr;
      size_t own_path = 0;
      size_t game_path = 0;
      for (uint32_t mode = 0; mode < 16; ++mode) {
        for (int iteration = 0; iteration < 62500 && differs == nullptr; ++iteration) {
          CpuState in = row_state();
          if ((iteration % 2) != 0) {
            for (size_t offset = ARENA_RSP; offset < ARENA_R15 + 0x68; offset += sizeof(uint32_t)) {
              const uint32_t x = CLASS_EDGES[random() % CLASS_EDGES.size()] | (static_cast<uint32_t>(random()) << 31);
              std::memcpy(arena.bytes.data() + offset, &x, sizeof(x));
            }
          }
          in.mxcsr = mxcsr_mode(mode);
          bool fell_back = false;
          differs = row_differs(in, ROWS_REGION, &fell_back);
          if (fell_back) {
            ++game_path;
          } else {
            ++own_path;
          }
        }
      }
      if (differs != nullptr) {
        std::printf("  whole states: %s differs\n", differs);
      }
      std::printf("  whole states: %zu rows on the stub's own path, %zu through the game's code\n", own_path, game_path);
      Expect(differs == nullptr && own_path > 100000 && game_path > 100000,
             "the sprite rows' stub: random and edge frames under 16 MXCSR modes leave the game's memory, kept "
             "registers and MXCSR");
    }
    {
      // Every overlap of the row, the frame and the two objects that the game's order of loads and stores can see, in
      // steps of 2 bytes: `moved` at `anchor` + [first, last]. Inside, the game's code must do the row (1.0f everywhere:
      // no other reason for it); at both ends the ranges only touch and the stub's own path runs. Any bits as well.
      struct Overlap {
        uint8_t moved = 0;
        uint8_t anchor = 0;
        int16_t first = 0;
        int16_t last = 0;
      };
      const char* differs = nullptr;
      bool inside_game = true;
      bool ends_own = true;
      for (const Overlap& overlap : {Overlap{RBX, RSP, -0x40, 0x88}, Overlap{RBX, R13, -0x1c, 0x34},
                                     Overlap{RBX, R15, 0x28, 0x58}, Overlap{R13, RSP, -0x4c, 0x7c},
                                     Overlap{R15, RSP, -0x70, 0x38}}) {
        for (int distance = overlap.first; distance <= overlap.last && differs == nullptr; distance += 2) {
          for (const bool ones : {true, false}) {
            CpuState in = (ones ? ones_row_state() : row_state());
            in.gpr[overlap.moved] = in.gpr[overlap.anchor] + static_cast<uint64_t>(int64_t{distance});
            bool fell_back = false;
            const char* run_differs = row_differs(in, ROWS_REGION, &fell_back);
            differs = ((differs != nullptr) ? differs : run_differs);
            if (!ones) continue;
            const bool end = (distance == overlap.first || distance == overlap.last);
            inside_game = inside_game && (end || fell_back);
            ends_own = ends_own && (!end || !fell_back);
          }
        }
      }
      if (differs != nullptr) {
        std::printf("  overlaps: %s differs\n", differs);
      }
      Expect(differs == nullptr, "the sprite rows' stub: every overlap of the row, the frame and the objects as the game");
      Expect(inside_game, "the sprite rows' stub: the game's code does every row that overlaps a range it reads");
      Expect(ends_own, "the sprite rows' stub: ranges that only touch stay on its own path");
    }
    {
      // The row and the objects at the start and at the end of memory with no access before and after it: the stub
      // reads and writes inside them. Four bytes past the end the game's region faults, and so does the stub. The frame
      // of these runs is on a stack of its own: Windows writes the fault's record below rsp.
      constexpr size_t FAULT_STACK = 0x10000;
      constexpr size_t PAGE = 0x1000;
      auto* pages =
          static_cast<uint8_t*>(VirtualAlloc(nullptr, FAULT_STACK + (4 * PAGE), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
      const auto low = reinterpret_cast<uintptr_t>(pages) + FAULT_STACK + PAGE;
      const uintptr_t high = low + (2 * PAGE);
      for (size_t offset = 0; offset < FAULT_STACK + (4 * PAGE); offset += sizeof(FLOAT_ONE)) {
        std::memcpy(pages + offset, &FLOAT_ONE, sizeof(FLOAT_ONE));
      }
      DWORD before = 0;
      VirtualProtect(at(low - PAGE), PAGE, PAGE_NOACCESS, &before);
      VirtualProtect(at(high), PAGE, PAGE_NOACCESS, &before);
      void* handler = AddVectoredExceptionHandler(1, ResumeAfterFault);
      // The frame on the fault stack, the row and the objects in the middle of the two pages, but `moved` at `value`.
      const auto edge_state = [&](uint8_t moved, uintptr_t value) {
        CpuState in = random_state();
        in.gpr[RSP] = reinterpret_cast<uintptr_t>(pages) + FAULT_STACK - PAGE;
        in.gpr[RBX] = low + 0x800;
        in.gpr[R13] = low + 0x900;
        in.gpr[R15] = low + 0xa00;
        in.gpr[moved] = value;
        in.gpr[RBP] = in.gpr[RSP] + 0x94;
        return in;
      };
      struct Edge {
        uint8_t moved = 0;
        uint8_t first = 0;
        uint8_t end = 0;
      };
      bool inside = true;
      bool game_faults = true;
      bool stub_faults = true;
      for (const Edge& edge : {Edge{RBX, 0x10, 0x38}, Edge{R13, 0x1c, 0x44}, Edge{R15, 0x60, 0x68}, Edge{RSP, 0, 0xa0}}) {
        // The frame's start has the thunk's own slot below it: only its end, which is 8 bytes past the game's frame
        // (rsp is 16-aligned and the frame 0x98 bytes; the saved registers follow it).
        for (const uintptr_t value : {low - edge.first, high - edge.end}) {
          if (edge.moved == RSP && value == low) continue;
          const CpuState in = edge_state(edge.moved, value);
          fault_seen = false;
          fault_expected = true;
          inside = inside && row_words_right(in) && !fault_seen && !fallback_taken();
          fault_expected = false;
        }
        if (edge.moved == RSP) continue;
        const CpuState in = edge_state(edge.moved, high - edge.end + 4);
        CpuState out;
        for (const bool ours : {false, true}) {
          fault_seen = false;
          fault_expected = true;
          run((ours ? ROWS_REGION : reinterpret_cast<uintptr_t>(reference_rows)), in, &out);
          fault_expected = false;
          if (ours) {
            stub_faults = stub_faults && fault_seen;
          } else {
            game_faults = game_faults && fault_seen;
          }
        }
      }
      RemoveVectoredExceptionHandler(handler);
      VirtualFree(pages, 0, MEM_RELEASE);
      Expect(inside, "the sprite rows' stub: a row, an object or the frame that ends (or starts) at memory without "
                     "access gives the game's words, without a fault");
      Expect(game_faults, "page ends control: the game's region faults on a row or an object four bytes past the end");
      Expect(stub_faults, "the sprite rows' stub faults where the game's region does");
    }
    {
      // The game's whole loop of four rows, from its counter's reset to the function's epilogue: the game's code around
      // the region sets r14, xmm4 and rbp itself and reads what the stub leaves. Any bits and realistic floats in turn,
      // 10^4 loops under each of the 16 MXCSR modes.
      std::memcpy(at(ROWS_REGION_END), region_end_bytes.data(), region_end_bytes.size());
      write_jump(ROWS_LOOP_END, exit_pad);
      const char* differs = nullptr;
      size_t own_path = 0;
      size_t game_path = 0;
      for (int iteration = 0; iteration < 160000 && differs == nullptr; ++iteration) {
        CpuState in = row_state();
        in.mxcsr = mxcsr_mode(static_cast<uint32_t>(iteration / 2) % 16);
        if ((iteration % 2) != 0) {
          for (size_t offset = 0; offset < arena.bytes.size(); offset += sizeof(float)) {
            const float value = realistic_float();
            std::memcpy(arena.bytes.data() + offset, &value, sizeof(value));
          }
        }
        in.gpr[RBX] = arena_at(0x340);
        in.gpr[R13] = arena_at(0x470);
        in.gpr[R15] = arena_at(0x4c0);
        bool fell_back = false;
        differs = row_differs(in, ROWS_LOOP, &fell_back);
        if (fell_back) {
          ++game_path;
        } else {
          ++own_path;
        }
      }
      std::memcpy(at(ROWS_LOOP_END), loop_end_bytes.data(), loop_end_bytes.size());
      write_jump(ROWS_REGION_END, exit_pad);
      if (differs != nullptr) {
        std::printf("  the loop: %s differs\n", differs);
      }
      std::printf("  the loop: %zu times every row on the stub's own path, %zu times a row through the game's code\n",
                  own_path, game_path);
      Expect(differs == nullptr && own_path > 10000 && game_path > 10000,
             "the game's loop of four rows with the stub leaves the game's memory, kept registers and MXCSR");
    }
    {
      // C-P: both factors of a product NaNs, quiet or signalling in each place, with different signs and payloads in
      // both orders, under all 16 MXCSR modes. The product is the first factor's NaN in the game's operand order, so
      // its word has that factor's sign; the memory, the kept registers and MXCSR are the game's.
      constexpr uint32_t QUIET = 0x7fc00000;
      constexpr uint32_t SIGNALLING = 0x7f800000;
      constexpr std::array<uint32_t, 2> PAYLOADS = {0x1234, 0x2bcd};
      const char* differs = nullptr;
      bool first_factor_sign = true;
      for (size_t index = 0; index < ROW_WORDS; ++index) {
        const Lane& lane = LANES[index];
        if (lane.base != BASE_PRODUCT) continue;
        // A case's bits: the first factor signalling, the second signalling, the first negative, the payloads swapped.
        for (uint32_t bits = 0; bits < 16 * 16 && differs == nullptr; ++bits) {
          CpuState in = ones_row_state();
          in.mxcsr = mxcsr_mode(bits >> 4);
          const bool first_negative = ((bits & 4) != 0);
          const uint32_t first = (((bits & 1) != 0) ? SIGNALLING : QUIET) | PAYLOADS[(bits >> 3) & 1]
                                 | (first_negative ? 0x80000000u : 0u);
          const uint32_t second = (((bits & 2) != 0) ? SIGNALLING : QUIET) | PAYLOADS[((bits >> 3) & 1) ^ 1]
                                  | (first_negative ? 0u : 0x80000000u);
          std::memcpy(at(in.gpr[RSP] + lane.offset), &first, sizeof(first));
          std::memcpy(at(in.gpr[RSP] + lane.second), &second, sizeof(second));
          bool fell_back = false;
          differs = row_differs(in, ROWS_REGION, &fell_back);
          uint16_t word = 0;
          std::memcpy(&word, at(in.gpr[RBX] + ROW_WORDS_OFFSET + (2 * index)), sizeof(word));
          first_factor_sign = first_factor_sign && !fell_back && word == (first_negative ? 0xfc00 : 0x7c00);
        }
      }
      if (differs != nullptr) {
        std::printf("  two NaN factors: %s differs\n", differs);
      }
      Expect(differs == nullptr, "C-P: both factors of a product NaNs, each kind, sign, payload and order under 16 MXCSR "
                                 "modes: the game's memory, kept registers and MXCSR");
      Expect(first_factor_sign, "C-P: the word of a product of two NaNs has the first factor's sign, on the stub's own "
                                "path");
    }
    if (avx2_here) {
      // C-Y: the upper halves of ymm0-15 at each of the stub's two ways out: zero after the AVX2 and the AVX-512 stub
      // (their vzeroupper; game_code.hpp says why that is allowed), as they came after the SSE2 stub.
      const YmmUppers expected = ((form == game_code::STUB_FORM_SSE2) ? uppers_in : YmmUppers{});
      const CpuState in = ones_row_state();
      const YmmUppers own_way = run_uppers(ROWS_REGION, in, uppers_in);
      Expect(!fallback_taken() && own_way == expected,
             "C-Y: the upper halves of ymm0-15 after the stub's own path (zero for AVX2 and AVX-512, as they came "
             "for SSE2)");
      std::memcpy(lane_source(LANES[0], in.gpr[RSP], in.gpr[R13], in.gpr[R15]), &DENORMAL_HALF_FIRST,
                  sizeof(DENORMAL_HALF_FIRST));
      const YmmUppers game_way = run_uppers(ROWS_REGION, in, uppers_in);
      Expect(fallback_taken() && game_way == expected,
             "C-Y: the upper halves of ymm0-15 after the stub's way to the game's code (zero for AVX2 and AVX-512, as "
             "they came for SSE2)");
    }
    if (form == game_code::STUB_FORM_AVX512) {
      // C-Z: the AVX-512 stub uses no register above 15, so zmm16-31 leave both of its ways out as they came (its
      // vzeroupper would not clear them, and the game's code never would). The harness first: a run of no code gives
      // them back, and code that zeroes zmm16 is seen.
      ZmmHigh high_in;
      for (std::array<uint8_t, 64>& value : high_in) {
        for (uint8_t& byte : value) {
          byte = static_cast<uint8_t>(1 + (random() % 255));
        }
      }
      const auto high_after = [&](uintptr_t target, const CpuState& in) {
        LoadZmmHigh(high_in);
        CpuState out;
        run(target, in, &out);
        ZmmHigh high_out;
        StoreZmmHigh(&high_out);
        return high_out;
      };
      const CpuState in = ones_row_state();
      Expect(high_after(capture, in) == high_in, "C-Z harness: a run of no code gives back zmm16-31");
      // vpxord zmm16, zmm16, zmm16; jmp capture.
      std::array<uint8_t, 11> zeroes_zmm16 = {0x62, 0xa1, 0x7d, 0x40, 0xef, 0xc0, 0xe9};
      auto* control = static_cast<uint8_t*>(api.code_near_game(zeroes_zmm16.size()));
      const auto to_capture = static_cast<int32_t>(static_cast<intptr_t>(capture)
                                                   - reinterpret_cast<intptr_t>(control + zeroes_zmm16.size()));
      std::memcpy(zeroes_zmm16.data() + 7, &to_capture, sizeof(to_capture));
      std::memcpy(control, zeroes_zmm16.data(), zeroes_zmm16.size());
      FlushInstructionCache(GetCurrentProcess(), control, zeroes_zmm16.size());
      Expect(high_after(reinterpret_cast<uintptr_t>(control), in) != high_in,
             "C-Z harness control: code that zeroes zmm16 is a difference");
      const ZmmHigh own_way = high_after(ROWS_REGION, in);
      Expect(!fallback_taken() && own_way == high_in, "C-Z: zmm16-31 after the AVX-512 stub's own path, as they came");
      std::memcpy(lane_source(LANES[0], in.gpr[RSP], in.gpr[R13], in.gpr[R15]), &DENORMAL_HALF_FIRST,
                  sizeof(DENORMAL_HALF_FIRST));
      const ZmmHigh game_way = high_after(ROWS_REGION, in);
      Expect(fallback_taken() && game_way == high_in,
             "C-Z: zmm16-31 after the AVX-512 stub's way to the game's code, as they came");
    }
  }
  if (sprite_mutant != nullptr) {
    std::printf("%s: %d checks, %d failure(s) (mutant %ls: the long runs are not run)\n",
                ((failures == 0) ? "PASS" : "FAIL"), checks, failures, argv[4]);
    return failures;
  }

  // The long runs: all 2^32 inputs on twelve threads (fewer where the machine has fewer; never more: the gate shares
  // the PC with other builds), an equal share each (the sprite rows' runs hold every form). With -bench only the first
  // 4096th of each share (about 2^20 inputs in all), so that the timing below does not wait; such a run says so and is
  // no gate. A job ends at the first input that differs, and the other threads' jobs soon after.
  const bool bench = (argc > 3 && std::wcscmp(argv[3], L"-bench") == 0);
  std::atomic<bool> input_differs = false;
  const auto inputs_equal = [&](const char* what, const auto& job) {
    // hardware_concurrency may say 0 (not known): one thread then.
    const size_t thread_count = std::clamp<size_t>(std::thread::hardware_concurrency(), 1, 12);
    // Thread `index` has the inputs from share_first(index) up to share_first(index + 1): 2^32 need not be a multiple
    // of the thread count, so the shares may differ by one input, and the last one ends at 2^32.
    const auto share_first = [thread_count](size_t index) { return ((uint64_t{1} << 32) * index) / thread_count; };
    std::vector<uint64_t> ends(thread_count);
    std::vector<uint64_t> bad(thread_count);
    std::vector<std::thread> threads(thread_count);
    input_differs = false;
    const auto start = std::chrono::steady_clock::now();
    for (size_t index = 0; index < thread_count; ++index) {
      const uint64_t first = share_first(index);
      ends[index] = (bench ? (first + (share_first(1) >> 12)) : share_first(index + 1));
      threads[index] = std::thread([&, index, first] { job(first, ends[index], index, &bad[index]); });
    }
    bool all_equal = true;
    for (size_t index = 0; index < thread_count; ++index) {
      threads[index].join();
      if (bad[index] != ends[index]) {
        all_equal = false;
        std::printf("  %s differs at input %#llx\n", what, bad[index]);
      }
    }
    const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
    std::printf("  %s: %zu threads, %s inputs in %.0f s\n", what, thread_count,
                (bench ? "about 2^20 (-bench: not the full run)" : "all 2^32"), took.count());
    return all_equal && !input_differs;
  };
  // Where the long runs enter each form of run_forms, in its order (filled before those runs): the game's entry for
  // the form whose jump the site holds, the stub's own start (where its site's jump leads) for the others.
  std::vector<uintptr_t> row_entries;
  // Inputs [first, last) as the float of `lane` alone (ROW_WORDS: of every lane at once), the other lanes 1.0f:
  // rows of their own memory, 64 a call of the bench's runner, once through each entry of row_entries: each time
  // their 20 words against the reference half's, and the way of the call's rows: the game's code for one of them
  // exactly when the call holds a denormal half. One pass for every form: the rows are filled and the reference half
  // is asked once an input, not once a form. *bad: the input that differs (the call's first for the way), or `last`;
  // the form is said in a line.
  // Ours: the other lanes hold 1.0f, one value for all of them; the lanes do not read each other.
  const auto lanes_differ = [&](size_t lane, uint64_t first, uint64_t last, uint64_t* bad) {
    constexpr size_t BATCH = 64;
    const size_t lanes_first = ((lane == ROW_WORDS) ? 0 : lane);
    const size_t lanes_end = ((lane == ROW_WORDS) ? ROW_WORDS : (lane + 1));
    std::vector<LightRow> rows(BATCH);
    std::array<RowPointers, BATCH> pointers;
    std::array<std::array<uint8_t*, ROW_WORDS>, BATCH> sources = {};
    for (size_t row = 0; row < BATCH; ++row) {
      for (size_t offset = 0; offset < rows[row].bytes.size(); offset += sizeof(FLOAT_ONE)) {
        std::memcpy(rows[row].bytes.data() + offset, &FLOAT_ONE, sizeof(FLOAT_ONE));
      }
      const auto memory = reinterpret_cast<uintptr_t>(rows[row].bytes.data());
      pointers[row] = {.rsp = memory + LIGHT_RSP, .rbx = memory + LIGHT_ROW, .r13 = memory + LIGHT_R13,
                       .r15 = memory + LIGHT_R15};
      for (size_t index = 0; index < ROW_WORDS; ++index) {
        sources[row][index] = lane_source(LANES[index], pointers[row].rsp, pointers[row].r13, pointers[row].r15);
      }
    }
    std::array<uint16_t, ROW_WORDS> expected;
    expected.fill(HALF_ONE);
    expected[ZERO_LANE] = 0;
    std::array<uint16_t, BATCH> halves = {};
    TlsSetValue(exit_slot, reinterpret_cast<void*>(rows_runner_next));
    *bad = last;
    for (uint64_t input = first; input < last && !input_differs.load(std::memory_order_relaxed); input += BATCH) {
      const size_t count = static_cast<size_t>(std::min<uint64_t>(BATCH, last - input));
      bool denormal = false;
      for (size_t row = 0; row < count; ++row) {
        const auto x = static_cast<uint32_t>(input + row);
        denormal = denormal || ((x & 0x7fffffff) >= DENORMAL_HALF_FIRST && (x & 0x7fffffff) < NORMAL_HALF_FIRST);
        for (size_t index = lanes_first; index < lanes_end; ++index) {
          if (LANES[index].base == BASE_ZERO) continue;
          std::memcpy(sources[row][index], &x, sizeof(x));
        }
        halves[row] = static_cast<uint16_t>(reinterpret_cast<HalfCall>(reference_half)(&x));
      }
      TlsSetValue(runner_end_slot, pointers.data() + count);
      for (size_t entry = 0; entry < row_entries.size(); ++entry) {
        for (size_t row = 0; row < count; ++row) {
          std::memset(at(pointers[row].rbx + ROW_WORDS_OFFSET), 0xa5, 2 * ROW_WORDS);
        }
        TlsSetValue(target_slot, reinterpret_cast<void*>(row_entries[entry]));
        TlsSetValue(fallback_slot, nullptr);
        reinterpret_cast<RowsRunner>(rows_runner)(pointers.data());
        uint64_t differs_at = ((fallback_taken() == denormal) ? last : input);
        for (size_t row = 0; row < count && differs_at == last; ++row) {
          for (size_t index = lanes_first; index < lanes_end; ++index) {
            expected[index] = ((index == ZERO_LANE) ? uint16_t{0} : halves[row]);
          }
          if (std::memcmp(at(pointers[row].rbx + ROW_WORDS_OFFSET), expected.data(), sizeof(expected)) != 0) {
            differs_at = input + row;
          }
        }
        if (differs_at == last) continue;
        std::printf("  the sprite rows' %s stub differs at input %#llx\n", STUB_FORM_WORDS[run_forms[entry]], differs_at);
        *bad = differs_at;
        input_differs = true;
        return;
      }
    }
  };
  uint32_t long_runs = 0;
  uint32_t long_runs_here = 0;
  // Whether the next long run is this part's.
  const auto is_ours = [&] {
    const bool ours = long_runs++ % part_count == part - 1;
    long_runs_here += (ours ? 1 : 0);
    return ours;
  };
  // The sprite rows' long runs, every form in one pass: the first form's stub behind its site's jump, each other
  // form's entered where its own site's jump leads (that jump was each case's way in above).
  if (failures != 0) {
    std::printf("  the sprite rows' long runs are skipped: a check above failed\n");
  } else {
    put_site(site_jumps[run_forms.front()].data());
    std::string forms_words;
    for (const game_code::StubForm form : run_forms) {
      row_entries.push_back((form == run_forms.front()) ? uintptr_t{ROWS_REGION} : stub_addresses[form]);
      forms_words += (forms_words.empty() ? "" : ", ");
      forms_words += STUB_FORM_WORDS[form];
    }
    const char* values = (bench ? "2^20 (-bench)" : "all 2^32");
    char what[96];
    std::snprintf(what, sizeof(what), "the sprite rows (%s), every lane at once", forms_words.c_str());
    char check[192];
    std::snprintf(check, sizeof(check), "the sprite rows' stubs (%s) give the game's words for %s values in every lane at once",
                  forms_words.c_str(), values);
    if (is_ours()) {
      Expect(inputs_equal(what, [&](uint64_t first, uint64_t last, size_t /*thread*/, uint64_t* bad) {
               lanes_differ(ROW_WORDS, first, last, bad);
             }),
             check);
    }
    for (size_t lane = 0; lane < ROW_WORDS && failures == 0; ++lane) {
      if (LANES[lane].base == BASE_ZERO || !is_ours()) continue;
      std::snprintf(what, sizeof(what), "the sprite rows (%s), lane %zu alone", forms_words.c_str(), lane);
      std::snprintf(check, sizeof(check), "the sprite rows' stubs (%s) give the game's words for %s values in lane %zu alone",
                    forms_words.c_str(), values, lane);
      Expect(inputs_equal(what, [&](uint64_t first, uint64_t last, size_t /*thread*/, uint64_t* bad) {
               lanes_differ(lane, first, last, bad);
             }),
             check);
    }
    std::printf("  part %u of %u: %u of %u long runs\n", part, part_count, long_runs_here, long_runs);
  }

  if (bench) {
    // The sprite rows, a row: the game's region (the reference copy, its calls to the copy of the half) against the
    // game's entry with our jump and each form's stub, over 256 rows of their own memory through the runner, each timed nine
    // times in turn, twice (A/A). The number for the rule: the stub is written by default only when it is at least
    // 2 times as fast a row on realistic rows. The second set has a denormal half in every row, so the game's code
    // does each one after the stub's checks (and the test's mark).
    constexpr size_t ROWS = 256;
    constexpr int PASSES = 4000;
    for (const game_code::StubForm form : run_forms) {
      put_site(site_jumps[form].data());
      for (const char* set : {"realistic", "denormal"}) {
        std::vector<LightRow> rows(ROWS);
        std::array<RowPointers, ROWS> pointers;
        size_t game_path = 0;
        TlsSetValue(exit_slot, reinterpret_cast<void*>(rows_runner_next));
        for (size_t row = 0; row < ROWS; ++row) {
          for (size_t offset = 0; offset < rows[row].bytes.size(); offset += sizeof(float)) {
            const float value = ((set[0] == 'd' && offset == LIGHT_RSP + 0x38) ? 1e-5f : realistic_float());
            std::memcpy(rows[row].bytes.data() + offset, &value, sizeof(value));
          }
          const auto memory = reinterpret_cast<uintptr_t>(rows[row].bytes.data());
          pointers[row] = {.rsp = memory + LIGHT_RSP, .rbx = memory + LIGHT_ROW, .r13 = memory + LIGHT_R13,
                           .r15 = memory + LIGHT_R15};
          TlsSetValue(target_slot, reinterpret_cast<void*>(ROWS_REGION));
          TlsSetValue(runner_end_slot, &pointers[row] + 1);
          TlsSetValue(fallback_slot, nullptr);
          reinterpret_cast<RowsRunner>(rows_runner)(&pointers[row]);
          game_path += (fallback_taken() ? 1 : 0);
        }
        TlsSetValue(runner_end_slot, pointers.data() + ROWS);
        const auto time_rows = [&](uintptr_t target) {
          TlsSetValue(target_slot, reinterpret_cast<void*>(target));
          const auto start = std::chrono::steady_clock::now();
          for (int pass = 0; pass < PASSES; ++pass) {
            reinterpret_cast<RowsRunner>(rows_runner)(pointers.data());
          }
          const std::chrono::duration<double, std::nano> took = std::chrono::steady_clock::now() - start;
          return took.count() / (double{PASSES} * ROWS);
        };
        for (const char* pass : {"A", "A'"}) {
          constexpr size_t TIMINGS = 9;
          std::array<double, TIMINGS> game = {};
          std::array<double, TIMINGS> ours = {};
          std::array<double, TIMINGS> times = {};
          for (size_t timing = 0; timing < TIMINGS; ++timing) {
            game[timing] = time_rows(reinterpret_cast<uintptr_t>(reference_rows));
            ours[timing] = time_rows(ROWS_REGION);
            times[timing] = game[timing] / ours[timing];
          }
          std::ranges::sort(game);
          std::ranges::sort(ours);
          std::ranges::sort(times);
          std::printf("  bench %s: the sprite rows (%s), %s rows (%zu of %zu through the game's code): the game's %.2f "
                      "ns a row, the stub %.2f ns, %.2f times as fast (%.2f .. %.2f)\n",
                      pass, STUB_FORM_WORDS[form], set, game_path, ROWS, game[TIMINGS / 2], ours[TIMINGS / 2],
                      times[TIMINGS / 2], times.front(), times.back());
        }
      }
    }
  }

  std::printf("  code near the game: %zu of %zu bytes handed out\n", near_code_used, FAKE_NEAR_CODE_BYTES);
  Expect(near_code_overruns == 0 && near_code_used <= FAKE_NEAR_CODE_BYTES / 4 * 3,
         "the fake loader's code near the game: no request ran past it, and a quarter of it is left");
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
