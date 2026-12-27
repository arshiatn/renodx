/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <bcrypt.h>
#include <intrin.h>
#include <xmmintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "../cpu_isa.hpp"
#include "../game_code.hpp"
#include "../loader_api.h"
#include "../sites.h"
#include "../trampoline.hpp"

#pragma comment(lib, "bcrypt")

// game_code_test's long runs (the sprite rows' stubs over every 2^32 inputs, over an hour of CPU time) and their
// remembered answer: they are asked again only when something their answer depends on has changed.
// This file is all that decides an answer besides what LongRunInputs points at, so nothing of the runs belongs outside
// it: neither how many threads ask how many inputs, nor whether a pass was whole, nor what is kept of it. Their key is
// one hash over: this file's bytes (LANES, the classes, the loop, the key's own rules), the machine code the compiler made of
// the loop, the compiler, the processor, and what the runs' own LongRunInputs lead to (each form's stub, the game's
// region and half in the image, the reference's copy of the half, the runner), as it stands in memory. A stub or the
// runner lies elsewhere when another row takes code near the game in front of it: a jump that leads where it has to
// counts by where it leads, any other by its bytes.
// A pass that differs under a key is kept beside the answers, as <answer>.red: a green pass with the same key before or
// after it means that the key misses something or that the machine is not sound, so no answer with this key is read or
// written until a person has deleted that file.
namespace twattila::attila64_plugin::test {

// The half's function is its whole held range; the region runs from the sprite rows' site to that stub's way on.
inline constexpr const Site& ROWS_SITE = SITES[LABEL_SPRITE_ROWS];
inline constexpr const HeldRange& HALF_RANGE = *std::ranges::find(HELD_RANGES, LABEL_HALF_ENTRY, &HeldRange::label);
inline constexpr uintptr_t HALF_ENTRY = HALF_RANGE.lo;
inline constexpr size_t HALF_BYTES = HALF_RANGE.hi - HALF_RANGE.lo;
inline constexpr uintptr_t ROWS_REGION = ROWS_SITE.address;
inline constexpr uintptr_t ROWS_REGION_END = SPRITE_ROWS_DONE;
// The sprite rows' site replaced one instruction; the game's next one, where the stub's second way out goes on.
inline constexpr std::array<uint8_t, 9> ROWS_SCRATCH_STORE = {0xf3, 0x0f, 0x11, 0x84, 0x24, 0x94, 0x00, 0x00, 0x00};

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
inline constexpr size_t ZERO_LANE = std::ranges::find(LANES, BASE_ZERO, &Lane::base) - LANES.begin();
// Where a lane's own float is (a product's: the factor it does not share).
[[nodiscard]] constexpr uintptr_t LaneSource(const Lane& lane, uintptr_t rsp, uintptr_t r13, uintptr_t r15) {
  switch (lane.base) {
    case BASE_R13:     return r13 + lane.offset;
    case BASE_R15:     return r15 + lane.offset;
    case BASE_PRODUCT: return rsp + ((lane.offset == SHARED_FACTOR) ? lane.second : lane.offset);
    default:           return rsp + lane.offset;
  }
}

inline constexpr uint32_t FLOAT_ONE = 0x3f800000;
inline constexpr uint16_t HALF_ONE = 0x3c00;
// a = a float's bits without the sign: the game's function has a path of its own for [DENORMAL_HALF_FIRST,
// NORMAL_HALF_FIRST), the halves below the smallest normal one.
inline constexpr uint32_t DENORMAL_HALF_FIRST = 0x33800000;
inline constexpr uint32_t NORMAL_HALF_FIRST = 0x38800000;

// The half's function as a caller calls it: only rax counts, and what the System V convention lets a callee change.
using HalfCall = uint32_t(ATTILA64_GAME_CALL*)(const uint32_t* value);
// One row for the runner of the long runs and the bench: the four registers the region reads through.
struct RowPointers {
  uint64_t rsp = 0;
  uint64_t rbx = 0;
  uint64_t r13 = 0;
  uint64_t r15 = 0;
};
using RowsRunner = void(ATTILA64_GAME_CALL*)(const RowPointers* rows);
// A row's memory of its own for the long runs and the bench: the frame, the row and the two objects, apart.
struct LightRow {
  alignas(64) std::array<uint8_t, 0x200> bytes = {};
};
inline constexpr size_t LIGHT_RSP = 0x40;   // [0x38, 0xd8)
inline constexpr size_t LIGHT_ROW = 0x100;  // [0x110, 0x138)
inline constexpr size_t LIGHT_R13 = 0x140;  // [0x15c, 0x184)
inline constexpr size_t LIGHT_R15 = 0x190;  // [0x1f0, 0x1f8)

inline constexpr uint64_t LONG_RUN_INPUTS = uint64_t{1} << 32;
// A long run asks one lane's float alone (ROW_WORDS: every lane's at once) for every input, the other lanes 1.0f.
inline constexpr auto LONG_RUN_LANES = [] {
  std::array<size_t, ROW_WORDS> lanes = {ROW_WORDS};
  size_t count = 1;
  for (size_t lane = 0; lane < ROW_WORDS; ++lane) {
    if (lane != ZERO_LANE) {
      lanes[count++] = lane;
    }
  }
  return lanes;
}();
static_assert(ZERO_LANE < ROW_WORDS && (2 * ROW_WORDS) % sizeof(uint64_t) == 0);

// A form of the sprite rows' stub: where the runs enter it, either its own first byte or ROWS_REGION, whose site's jump
// leads to it, and what the key needs to know of it.
struct LongRunForm {
  uintptr_t entry = 0;
  const char* name = nullptr;
  size_t stub_bytes = 0;
  std::span<const game_code::StubExit> exits;
};
// What the runs take from the test.
struct LongRunInputs {
  std::vector<LongRunForm> forms;
  std::vector<size_t> run_lanes;  // of LONG_RUN_LANES
  RowsRunner rows_runner = nullptr;
  uintptr_t rows_runner_next = 0;
  HalfCall reference_half = nullptr;
  DWORD target_slot = 0;
  DWORD exit_slot = 0;
  DWORD fallback_slot = 0;
  DWORD runner_end_slot = 0;
  // For the key: the runner's code from its first way out on, with the marked one and the runner behind it, to its end.
  uintptr_t exit_pad = 0;
  uintptr_t fallback_pad = 0;
  uintptr_t rows_runner_end = 0;
};

// 32 rows a call of the runner: their memory fits a core's first cache.
inline constexpr size_t LONG_RUN_BATCH = 32;
// Never more threads: the gate shares the PC with other builds.
inline constexpr size_t LONG_RUN_THREADS_MAX = 12;
// A share starts at a multiple of 32, as the classes do: no call holds inputs of two classes, whose ways its one mark
// could not tell apart, with any number of threads.
[[nodiscard]] constexpr uint64_t LongRunShareFirst(size_t index, size_t thread_count) {
  return (LONG_RUN_INPUTS / LONG_RUN_BATCH * index / thread_count) * LONG_RUN_BATCH;
}
static_assert(DENORMAL_HALF_FIRST % LONG_RUN_BATCH == 0 && NORMAL_HALF_FIRST % LONG_RUN_BATCH == 0);
static_assert([] {
  for (size_t thread_count = 1; thread_count <= LONG_RUN_THREADS_MAX; ++thread_count) {
    if (LongRunShareFirst(0, thread_count) != 0 || LongRunShareFirst(thread_count, thread_count) != LONG_RUN_INPUTS) {
      return false;
    }
    for (size_t index = 0; index < thread_count; ++index) {
      if (LongRunShareFirst(index, thread_count) % LONG_RUN_BATCH != 0) return false;
    }
  }
  return true;
}());

struct LongRunThread {
  std::array<LightRow, LONG_RUN_BATCH> rows;
  std::array<RowPointers, LONG_RUN_BATCH> pointers;
  std::array<std::array<uint8_t*, ROW_WORDS>, LONG_RUN_BATCH> sources = {};
  // Each row's words as they must be. Written once a run, well ahead of the compares: a word stored just before the
  // compare's wider load of it holds the CPU up at every row.
  std::array<std::array<uint16_t, ROW_WORDS>, LONG_RUN_BATCH> expected;
  std::array<uint16_t, LONG_RUN_BATCH> halves = {};
  std::array<uint8_t, 2 * ROW_WORDS> other_words;
  // As pointers: AskLongRuns must hold no reference out of itself.
  decltype(&TlsSetValue) set_slot = &TlsSetValue;
  decltype(&TlsGetValue) get_slot = &TlsGetValue;
  uint64_t inputs_asked = 0;
  bool differs = false;
  size_t run_index = 0;
  size_t form_index = 0;
  uint64_t differs_at = 0;
};

// The inputs [first, last): once a run through each entry: each time the rows' 20 words against the reference half's, and
// the way of the call's rows: the game's code for one of them exactly when the call holds a denormal half. The
// reference half is asked once an input, not once a run and form: its answer is the input's alone.
// Its machine code is a piece of the key, so nothing in it leads out of it (a call by name, memcmp's too, a constant in
// memory, the stack cookie that safebuffers leaves out): that would make the key change with every other line of the test.
__declspec(noinline, safebuffers) static void AskLongRuns(const LongRunInputs& inputs, uint64_t first, uint64_t last,
                                             std::atomic<bool>* one_differs, LongRunThread* thread) {
  thread->set_slot(inputs.exit_slot, reinterpret_cast<void*>(inputs.rows_runner_next));
  for (uint64_t input = first; input < last && !one_differs->load(std::memory_order_relaxed); input += LONG_RUN_BATCH) {
    const size_t count = static_cast<size_t>(std::min<uint64_t>(LONG_RUN_BATCH, last - input));
    bool denormal = false;
    for (size_t row = 0; row < count; ++row) {
      const auto x = static_cast<uint32_t>(input + row);
      denormal = denormal || ((x & 0x7fffffff) >= DENORMAL_HALF_FIRST && (x & 0x7fffffff) < NORMAL_HALF_FIRST);
      thread->halves[row] = static_cast<uint16_t>(inputs.reference_half(&x));
    }
    thread->set_slot(inputs.runner_end_slot, thread->pointers.data() + count);
    for (size_t run_index = 0; run_index < inputs.run_lanes.size(); ++run_index) {
      const size_t lane = inputs.run_lanes[run_index];
      const size_t lanes_first = ((lane == ROW_WORDS) ? 0 : lane);
      const size_t lanes_end = ((lane == ROW_WORDS) ? ROW_WORDS : (lane + 1));
      for (size_t row = 0; row < count; ++row) {
        const auto x = static_cast<uint32_t>(input + row);
        for (size_t index = lanes_first; index < lanes_end; ++index) {
          if (index == ZERO_LANE) continue;
          std::memcpy(thread->sources[row][index], &x, sizeof(x));
          thread->expected[row][index] = thread->halves[row];
        }
      }
      for (size_t form_index = 0; form_index < inputs.forms.size(); ++form_index) {
        for (size_t row = 0; row < count; ++row) {
          std::memcpy(reinterpret_cast<uint8_t*>(thread->pointers[row].rbx + ROW_WORDS_OFFSET), thread->other_words.data(),
                      2 * ROW_WORDS);
        }
        thread->set_slot(inputs.target_slot, reinterpret_cast<void*>(inputs.forms[form_index].entry));
        thread->set_slot(inputs.fallback_slot, nullptr);
        inputs.rows_runner(thread->pointers.data());
        // The input that differs: the call's first for the way.
        uint64_t differs_at = (((thread->get_slot(inputs.fallback_slot) != nullptr) == denormal) ? last : input);
        for (size_t row = 0; row < count && differs_at == last; ++row) {
          uint64_t differing_bits = 0;
          for (size_t offset = 0; offset < 2 * ROW_WORDS; offset += sizeof(uint64_t)) {
            uint64_t words = 0;
            uint64_t expected_words = 0;
            std::memcpy(&words, reinterpret_cast<const uint8_t*>(thread->pointers[row].rbx + ROW_WORDS_OFFSET + offset),
                        sizeof(words));
            std::memcpy(&expected_words, reinterpret_cast<const uint8_t*>(thread->expected[row].data()) + offset,
                        sizeof(expected_words));
            differing_bits |= words ^ expected_words;
          }
          if (differing_bits != 0) {
            differs_at = input + row;
          }
        }
        if (differs_at == last) continue;
        thread->differs = true;
        thread->run_index = run_index;
        thread->form_index = form_index;
        thread->differs_at = differs_at;
        *one_differs = true;
        return;
      }
      for (size_t row = 0; row < count; ++row) {
        for (size_t index = lanes_first; index < lanes_end; ++index) {
          if (index == ZERO_LANE) continue;
          std::memcpy(thread->sources[row][index], &FLOAT_ONE, sizeof(FLOAT_ONE));
          thread->expected[row][index] = HALF_ONE;
        }
      }
    }
    thread->inputs_asked += count;
  }
}

// One thing the answer depends on. A piece that is no code has address 0 and no jumps.
struct KeyPiece {
  // A rel32 that leads to `target` counts as `stands_for` (the target's address in the game, or a number for a place near
  // the game, whose address says nothing), so that the piece counts the same wherever it lies.
  struct Jump {
    size_t rel32_offset = 0;
    uintptr_t target = 0;
    uint32_t stands_for = 0;
  };
  std::string name;
  std::vector<uint8_t> bytes;
  uintptr_t address = 0;
  std::vector<Jump> jumps;
};

[[nodiscard]] static std::string Sha256(std::span<const uint8_t> bytes) {
  std::array<uint8_t, 32> digest = {};
  if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()),
                 digest.data(), static_cast<ULONG>(digest.size()))
      != 0) {
    return {};
  }
  std::string words;
  for (const uint8_t byte : digest) {
    std::format_to(std::back_inserter(words), "{:02x}", byte);
  }
  return words;
}

// The hash over every piece: its name, its size and its bytes, each jump that leads where it has to as what it stands for.
// Empty: a piece without bytes or no hash, so there is no key.
[[nodiscard]] static std::string AnswerKey(std::span<const KeyPiece> pieces) {
  std::vector<uint8_t> all;
  for (const KeyPiece& piece : pieces) {
    if (piece.bytes.empty()) return {};
    const std::string head = std::format("{} {}\n", piece.name, piece.bytes.size());
    all.insert(all.end(), head.begin(), head.end());
    const size_t start = all.size();
    all.insert(all.end(), piece.bytes.begin(), piece.bytes.end());
    for (const KeyPiece::Jump& jump : piece.jumps) {
      int32_t displacement = 0;
      std::memcpy(&displacement, piece.bytes.data() + jump.rel32_offset, sizeof(displacement));
      const bool leads_there = (piece.address + jump.rel32_offset + sizeof(displacement) + displacement == jump.target);
      if (leads_there) {
        std::memcpy(all.data() + start + jump.rel32_offset, &jump.stands_for, sizeof(jump.stands_for));
      }
      all.push_back(leads_there ? 1 : 0);
    }
  }
  return Sha256(all);
}

// The first byte of the stub that `entry` leads to.
[[nodiscard]] static uintptr_t StubBehind(uintptr_t entry) {
  if (entry != ROWS_REGION) return entry;
  int32_t displacement = 0;
  std::memcpy(&displacement, reinterpret_cast<const uint8_t*>(entry + 1), sizeof(displacement));
  return entry + trampoline::JUMP_BYTES + displacement;
}

// All that an answer depends on: this file, the loop's machine code, the compiler, the processor, and what the runs with
// these `inputs` enter and call, read where they enter and call it.
[[nodiscard]] static std::vector<KeyPiece> LongRunKeyPieces(const LongRunInputs& inputs) {
  const auto text_piece = [](const char* name, std::string_view text) {
    return KeyPiece{.name = name, .bytes = {text.begin(), text.end()}};
  };
  const auto code_piece = [](std::string name, uintptr_t address, size_t size, std::vector<KeyPiece::Jump> jumps) {
    const auto* const code = reinterpret_cast<const uint8_t*>(address);
    return KeyPiece{.name = std::move(name), .bytes = {code, code + size}, .address = address, .jumps = std::move(jumps)};
  };
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
  constexpr uint8_t FILE_BYTES[] = {
#embed "sprite_long_runs.hpp"
  };
#pragma clang diagnostic pop
  KeyPiece file = {.name = "the long runs' file", .bytes = {std::begin(FILE_BYTES), std::end(FILE_BYTES)}};
  // The line ends are the checkout's, not the file's.
  std::erase(file.bytes, uint8_t{'\r'});

  // The machine code changes with every compiler switch that reaches the loop.
  KeyPiece loop = {.name = "the loop's machine code"};
  DWORD64 image_base = 0;
  const auto loop_address = reinterpret_cast<DWORD64>(&AskLongRuns);
  if (const RUNTIME_FUNCTION* function = RtlLookupFunctionEntry(loop_address, &image_base, nullptr);
      function != nullptr && image_base + function->BeginAddress == loop_address) {
    loop.bytes.assign(reinterpret_cast<const uint8_t*>(loop_address),
                      reinterpret_cast<const uint8_t*>(image_base + function->EndAddress));
  }

  std::array<int, 12> brand = {};
  std::array<int, 4> leaf1 = {};
  __cpuid(leaf1.data(), 1);
  for (int part = 0; part < 3; ++part) {
    __cpuid(brand.data() + (4 * part), static_cast<int>(0x80000002u + part));
  }
  const cpu_isa::CpuFeatures cpu = cpu_isa::ReadCpuFeatures();
  const std::string_view brand_text(reinterpret_cast<const char*>(brand.data()), sizeof(brand));
#if defined(_DLL)
  constexpr const char* RUNTIME = "DLL";
#else
  constexpr const char* RUNTIME = "static";
#endif
  std::vector<KeyPiece> pieces = {
      std::move(file),
      std::move(loop),
      text_piece("the compiler", std::format("clang {}, MSVC {}, library {}, C++ {}, C library {}", __clang_version__,
                                             _MSC_FULL_VER, _MSVC_STL_UPDATE, __cplusplus, RUNTIME)),
      text_piece("the processor", std::format("{}, signature {:#x}, leaf 1 {:#x}, leaf 7 {:#x}, state {:#x}",
                                              brand_text.substr(0, brand_text.find('\0')), leaf1[0], cpu.leaf1_ecx,
                                              cpu.leaf7_ebx, cpu.enabled_state)),
  };

  std::string entry_words;
  for (const LongRunForm& form : inputs.forms) {
    std::vector<KeyPiece::Jump> exits;
    for (const game_code::StubExit& stub_exit : form.exits) {
      exits.push_back(
          {.rel32_offset = stub_exit.rel32_offset, .target = stub_exit.target, .stands_for = stub_exit.target});
    }
    pieces.push_back(
        code_piece(std::format("the {} stub", form.name), StubBehind(form.entry), form.stub_bytes, std::move(exits)));
    entry_words += ((form.entry == ROWS_REGION) ? ", by the region" : ", by its stub");
  }
  pieces.push_back(code_piece(
      "the game's region", ROWS_REGION, ROWS_REGION_END + trampoline::JUMP_BYTES - ROWS_REGION,
      {{.rel32_offset = 1, .target = StubBehind(ROWS_REGION), .stands_for = 1},
       {.rel32_offset = SPRITE_ROWS_FALLBACK + 1 - ROWS_REGION, .target = inputs.fallback_pad, .stands_for = 2},
       {.rel32_offset = ROWS_REGION_END + 1 - ROWS_REGION, .target = inputs.exit_pad, .stands_for = 3}}));
  pieces.push_back(code_piece("the game's half", HALF_ENTRY, HALF_BYTES, {}));
  pieces.push_back(code_piece("the reference half", reinterpret_cast<uintptr_t>(inputs.reference_half), HALF_BYTES, {}));
  // The marked way out ends with its jump to the game's code; the runner follows it. What the runs enter must lie in the
  // piece, else it has no bytes and there is no key.
  constexpr uint32_t BEHIND_FALLBACK = SPRITE_ROWS_FALLBACK + static_cast<uint32_t>(ROWS_SCRATCH_STORE.size());
  const auto rows_runner = reinterpret_cast<uintptr_t>(inputs.rows_runner);
  const bool in_order = (inputs.exit_pad < inputs.fallback_pad && inputs.fallback_pad < rows_runner
                         && rows_runner < inputs.rows_runner_next && inputs.rows_runner_next < inputs.rows_runner_end);
  pieces.push_back(code_piece("the runner", inputs.exit_pad, (in_order ? inputs.rows_runner_end - inputs.exit_pad : 0),
                              {{.rel32_offset = rows_runner - sizeof(int32_t) - inputs.exit_pad, .target = BEHIND_FALLBACK,
                                .stands_for = BEHIND_FALLBACK}}));
  pieces.push_back(text_piece(
      "the places",
      std::format("slots {} {} {} {}, ways out +{}, runner +{}, next row +{}, region {:#x}, half {:#x}, forms{}",
                  inputs.target_slot, inputs.exit_slot, inputs.fallback_slot, inputs.runner_end_slot,
                  inputs.fallback_pad - inputs.exit_pad, rows_runner - inputs.exit_pad,
                  inputs.rows_runner_next - inputs.exit_pad, ROWS_REGION, HALF_ENTRY, entry_words)));
  return pieces;
}

[[nodiscard]] static std::string LongRunWords(size_t lane) {
  return ((lane == ROW_WORDS) ? std::string("every lane at once") : std::format("lane {} alone", lane));
}

// The long runs in one pass over the inputs, and what may be kept of it.
struct LongRunPass {
  std::string key;
  std::vector<LongRunThread> shares;     // what each thread found
  std::vector<std::string> differences;  // in words: the form's stub, the run, the input
  uint64_t inputs_asked = 0;
  // Every long run of LONG_RUN_LANES over every one of the 2^32 inputs in each form's own stub, and nothing differs.
  bool whole_and_right = false;
};

// An equal share a thread, one thread where the machine does not say how many it has. `share_shift`: only the first
// 2^-shift of each share (the bench's, which is no gate). The first difference ends the pass on every thread.
[[nodiscard]] static LongRunPass AskLongRunsOnThreads(const LongRunInputs& inputs, uint32_t share_shift) {
  const size_t thread_count = std::clamp<size_t>(std::thread::hardware_concurrency(), 1, LONG_RUN_THREADS_MAX);
  LongRunPass pass = {.key = AnswerKey(LongRunKeyPieces(inputs)), .shares = std::vector<LongRunThread>(thread_count)};
  std::atomic<bool> one_differs = false;
  std::vector<std::thread> threads;
  for (size_t index = 0; index < thread_count; ++index) {
    threads.emplace_back([&, index] {
      LongRunThread& share = pass.shares[index];
      for (size_t row = 0; row < LONG_RUN_BATCH; ++row) {
        for (size_t offset = 0; offset < share.rows[row].bytes.size(); offset += sizeof(FLOAT_ONE)) {
          std::memcpy(share.rows[row].bytes.data() + offset, &FLOAT_ONE, sizeof(FLOAT_ONE));
        }
        const auto memory = reinterpret_cast<uintptr_t>(share.rows[row].bytes.data());
        share.pointers[row] = {.rsp = memory + LIGHT_RSP, .rbx = memory + LIGHT_ROW, .r13 = memory + LIGHT_R13,
                               .r15 = memory + LIGHT_R15};
        for (size_t lane = 0; lane < ROW_WORDS; ++lane) {
          share.sources[row][lane] = reinterpret_cast<uint8_t*>(
              LaneSource(LANES[lane], memory + LIGHT_RSP, memory + LIGHT_R13, memory + LIGHT_R15));
        }
        share.expected[row].fill(HALF_ONE);
        share.expected[row][ZERO_LANE] = 0;
      }
      share.other_words.fill(0xa5);
      // Windows starts a thread with this value: every exception masked, to nearest, denormals as they are.
      _mm_setcsr(0x1f80);
      const uint64_t first = LongRunShareFirst(index, thread_count);
      const uint64_t size = LongRunShareFirst(index + 1, thread_count) - first;
      AskLongRuns(inputs, first, first + (size >> share_shift), &one_differs, &share);
    });
  }
  for (std::thread& thread : threads) {
    thread.join();
  }
  for (const LongRunThread& share : pass.shares) {
    pass.inputs_asked += share.inputs_asked;
    if (!share.differs) continue;
    pass.differences.push_back(std::format("{} stub, {}, differs at input {:#x}", inputs.forms[share.form_index].name,
                                           LongRunWords(inputs.run_lanes[share.run_index]), share.differs_at));
  }
  std::vector<uintptr_t> stubs;
  for (const LongRunForm& form : inputs.forms) {
    stubs.push_back(StubBehind(form.entry));
  }
  std::ranges::sort(stubs);
  const bool each_form_asked = (!stubs.empty() && std::ranges::adjacent_find(stubs) == stubs.end());
  pass.whole_and_right = !pass.key.empty() && pass.differences.empty() && pass.inputs_asked == LONG_RUN_INPUTS && each_form_asked
                         && std::ranges::equal(inputs.run_lanes, LONG_RUN_LANES);
  return pass;
}

// The set variable's words, or nothing.
[[nodiscard]] static std::wstring EnvironmentWords(const wchar_t* name) {
  std::wstring words(GetEnvironmentVariableW(name, nullptr, 0), L'\0');
  words.resize(GetEnvironmentVariableW(name, words.data(), static_cast<DWORD>(words.size())));
  return words;
}

using AnswerTime = std::chrono::sys_seconds;
inline constexpr std::chrono::days ANSWER_AGE_MAX{30};

// The whole file of a green answer: its last line is the hash of the others.
[[nodiscard]] static std::string AnswerText(std::string_view key, AnswerTime asked) {
  const std::string text = std::format(
      "game_code_test: the sprite rows' {} long runs over all {} inputs, every one asked and right\nkey {}\nasked {} = "
      "{:%Y-%m-%d %H:%M:%S} UTC\n",
      LONG_RUN_LANES.size(), LONG_RUN_INPUTS, key, asked.time_since_epoch().count(), asked);
  return text + "hash " + Sha256({reinterpret_cast<const uint8_t*>(text.data()), text.size()}) + "\n";
}

struct RememberedAnswer {
  bool right = false;
  AnswerTime asked = {};
  std::string why_not;
};
// `text` counts only when it is byte for byte the answer this key would have got at the time it names.
[[nodiscard]] static RememberedAnswer ReadAnswer(std::string_view text, std::string_view key, AnswerTime now) {
  constexpr std::string_view ASKED = "\nasked ";
  const size_t asked_at = text.find(ASKED);
  int64_t seconds = -1;
  if (asked_at != std::string_view::npos) {
    std::from_chars(text.data() + asked_at + ASKED.size(), text.data() + text.size(), seconds);
  }
  // A made-up time may lie past the calendar's years.
  if (key.empty() || seconds < 0 || seconds > now.time_since_epoch().count()) {
    return {.why_not = "the remembered answer is damaged or not of this key"};
  }
  const AnswerTime asked{std::chrono::seconds(seconds)};
  if (text != AnswerText(key, asked)) return {.why_not = "the remembered answer is damaged or not of this key"};
  if (now - asked > ANSWER_AGE_MAX) return {.asked = asked, .why_not = "the remembered answer is over 30 days old"};
  return {.right = true, .asked = asked};
}

// Where the answer with this key lies in the answers' folder, and what a pass that differed under it left.
[[nodiscard]] static std::filesystem::path AnswerPath(const std::filesystem::path& answers, std::string_view key) {
  return answers / std::format("sprite_long_runs_{}.txt", key.substr(0, 32));
}
[[nodiscard]] static std::filesystem::path RedPath(const std::filesystem::path& answers, std::string_view key) {
  std::filesystem::path red_path = AnswerPath(answers, key);
  red_path += ".red";
  return red_path;
}
// A red file that cannot be looked at counts as there.
[[nodiscard]] static bool RedIsThere(const std::filesystem::path& answers, std::string_view key) {
  std::error_code error;
  return std::filesystem::status(RedPath(answers, key), error).type() != std::filesystem::file_type::not_found;
}

[[nodiscard]] static RememberedAnswer FindAnswer(const std::filesystem::path& answers, std::string_view key,
                                                 AnswerTime now) {
  if (RedIsThere(answers, key)) {
    return {.why_not = std::format("a pass with this key differed, find the cause, then delete {}",
                                   RedPath(answers, key).string())};
  }
  std::ifstream file(AnswerPath(answers, key), std::ios::binary);
  if (!file) return {.why_not = "no answer with this key is remembered"};
  return ReadAnswer(std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()), key, now);
}

// Keeps what may be kept of a pass in the answers' folder. Returns what it did, in words.
[[nodiscard]] static std::string KeepAnswer(const std::filesystem::path& answers, const LongRunPass& pass,
                                            AnswerTime now) {
  const std::filesystem::path answer_path = AnswerPath(answers, pass.key);
  std::error_code error;
  if (!pass.differences.empty()) {
    // First this file: the older answer may be held by a reader, and then it stays.
    std::ofstream file(RedPath(answers, pass.key), std::ios::binary | std::ios::app);
    file << std::format("key {}\nasked {:%Y-%m-%d %H:%M:%S} UTC\n", pass.key, now);
    for (const std::string& difference : pass.differences) {
      file << "the sprite rows' " << difference << "\n";
    }
    file.close();
    std::filesystem::remove(answer_path, error);
    return std::format("{} {}", (file ? "not remembered, and none with this key until a person deletes"
                                      : "not remembered, BUT THE DIFFERENCE COULD NOT BE WRITTEN to"),
                       RedPath(answers, pass.key).string());
  }
  if (!pass.whole_and_right) return "not remembered: the pass was not whole";
  if (RedIsThere(answers, pass.key)) {
    return std::format("not remembered: another pass with this key differed, find the cause, then delete {}",
                       RedPath(answers, pass.key).string());
  }
  const std::filesystem::path unfinished =
      answers / std::format("sprite_long_runs_{}.unfinished", GetCurrentProcessId());
  std::ofstream file(unfinished, std::ios::binary | std::ios::trunc);
  file << AnswerText(pass.key, now);
  file.close();
  if (file) {
    std::filesystem::rename(unfinished, answer_path, error);
    if (!error) return "remembered";
  }
  std::filesystem::remove(unfinished, error);
  return "not remembered: the file could not be written";
}

}  // namespace twattila::attila64_plugin::test
