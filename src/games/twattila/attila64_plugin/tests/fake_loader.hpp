/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <werapi.h>
#include <xmmintrin.h>

#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../game_code.hpp"
#include "../loader_api.h"
#include "../plugin_block.h"
#include "../sites.h"
#include "../steady_shadows.hpp"
#include "../tweaks.h"
#include "../tweaks.hpp"

// The tests' stand-in for the 64-bit Attila loader: its plugin interface v1 written from its documented behaviour (an
// entry hook copies the first bytes to code near the game, jumps back after them, and enters through
// mov rax, imm64; jmp rax), its stack-check rewrite, the game's address range, the engine value objects as the game's
// static constructors leave them, and the plugin DLL's whole init.
namespace twattila::attila64_plugin::test {

inline constexpr uintptr_t GAME_RESERVE_END = 0x527d000;  // the last load segment's end, page-rounded
// The hand-over row's second point (hand_over.hpp OnPoint's index; the first is 0).
inline constexpr size_t LATE_POINT = 1;

enum HookMode : uint8_t { HOOK_NORMAL, HOOK_NO_MEMORY, HOOK_WRITE_FAILS };

static int checks = 0;
static int failures = 0;
// The battle core's watchdog logs from a timer thread.
static std::shared_mutex log_mutex;
static std::vector<std::string> log_lines;
static HookMode hook_mode = HOOK_NORMAL;
// The calls FakePatch refuses of the ones still to come: bit 0 = the next, bit 1 = the one after; 0 = none.
static uint32_t failing_patch_calls = 0;
// FakePatch refuses each call at an address this says yes to, whatever the bits above say; nullptr: none.
static bool (*refused_patch)(uintptr_t at) = nullptr;
// The calls FakePatch answers "written" to and writes nothing, by the same bits.
static uint32_t lying_patch_calls = 0;
// The same for FakeHook: a refused call finds no memory near the game.
static uint64_t failing_hook_calls = 0;
// The calls FakeHook answers with its 32 filled bytes and leaves the site as it was, by the same bits.
static uint64_t lying_hook_calls = 0;
// The same for FakeCodeNearGame's calls for more than no bytes.
static uint64_t failing_code_calls = 0;
// Set by a case that picks the refused requests by their size instead (an init whose earlier rows ask too): nullptr
// = none.
static bool (*refused_code)(size_t n) = nullptr;
// The calls of FakeCodeNearGame's for more than no bytes, by the same bits, that first pass over code_skip_bytes:
// memory the loader took for itself in between.
static uint64_t skipping_code_calls = 0;
static size_t code_skip_bytes = 0;
// Every address FakePatch or FakeHook was asked for, refused or not; cleared with the log at a test's init.
static std::vector<uintptr_t> loader_sites;

static void Expect(bool ok, const char* what) {
  ++checks;
  if (ok) return;
  ++failures;
  std::printf("FAIL: %s\n", what);
  // A failed check is on disk before anything behind it runs: a crash there must not take the line with it.
  std::fflush(stdout);
}

static void FakeLog(const char* format, ...) noexcept {
  char line[1024];
  va_list arguments;
  va_start(arguments, format);
  std::vsnprintf(line, sizeof(line), format, arguments);
  va_end(arguments);
  std::printf("  log: %s\n", line);
  const std::scoped_lock lock(log_mutex);
  log_lines.emplace_back(line);
}

static bool Logged(const char* text) {
  const std::shared_lock lock(log_mutex);
  for (const std::string& line : log_lines) {
    if (line.find(text) != std::string::npos) return true;
  }
  return false;
}

static size_t LoggedCount(std::string_view text) {
  const std::shared_lock lock(log_mutex);
  return static_cast<size_t>(
      std::ranges::count_if(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; }));
}

// The loader's own room near the game: one 8 KB page for a whole game run, its own stubs included.
inline constexpr size_t LOADER_NEAR_CODE_BYTES = 0x2000;
// Execute-read-write memory in rel32 reach of the game, handed out front to back: FAKE_NEAR_CODE_BYTES, many of the
// loader's pages, since one test process stands for many game runs (near_code_used: all bytes handed out so far, for a
// test of one run's use; game_code_test, the largest user, prints its total and fails past three quarters). A request
// past them gets nullptr, as from a full page, and one line naming the cause (near_code_overruns counts them).
inline constexpr size_t FAKE_NEAR_CODE_BYTES = 240 * LOADER_NEAR_CODE_BYTES;
static size_t near_code_used = 0;
static size_t near_code_overruns = 0;
static void* FakeCodeNearGame(size_t n) noexcept {
  static uint8_t* pages = nullptr;
  for (uintptr_t at = 0x5300000; pages == nullptr && at < 0x60000000; at += 0x10000) {
    pages = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(at), FAKE_NEAR_CODE_BYTES,
                                               MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
  }
  const bool refused =
      n != 0 && ((failing_code_calls & 1u) != 0 || (refused_code != nullptr && refused_code(n)));
  const size_t skipped = ((n != 0 && (skipping_code_calls & 1u) != 0) ? code_skip_bytes : 0);
  if (n != 0) {
    failing_code_calls >>= 1;
    skipping_code_calls >>= 1;
  }
  if (refused || pages == nullptr || hook_mode == HOOK_NO_MEMORY) return nullptr;
  if (near_code_used + skipped + n > FAKE_NEAR_CODE_BYTES) {
    ++near_code_overruns;
    std::printf("  fake loader: code near the game: %zu bytes asked with %zu of %zu handed out: nullptr, the arena is "
                "full\n",
                n, near_code_used + skipped, FAKE_NEAR_CODE_BYTES);
    return nullptr;
  }
  near_code_used += skipped + n;
  return pages + near_code_used - n;
}

static int FakePatch(uintptr_t at, const uint8_t* expect, const uint8_t* bytes, size_t len) noexcept {
  loader_sites.push_back(at);
  const bool refused = (failing_patch_calls & 1u) != 0;
  failing_patch_calls >>= 1;
  const bool lying = (lying_patch_calls & 1u) != 0;
  lying_patch_calls >>= 1;
  if (refused || (refused_patch != nullptr && refused_patch(at))) return 0;
  if (std::memcmp(reinterpret_cast<void*>(at), expect, len) != 0) return 0;
  if (!lying) {
    std::memcpy(reinterpret_cast<void*>(at), bytes, len);
  }
  return 1;
}

// 32 bytes near the game: [0, len) the copied bytes, then jmp rel32 to at + len; at 16 the way in to fn. The site gets
// a jmp rel32 to the way in. Lengths 12..15 would overlap the way in, so this stand-in refuses them.
static void* FakeHook(uintptr_t at, const uint8_t* expect, int len, void* fn) noexcept {
  loader_sites.push_back(at);
  auto* site = reinterpret_cast<uint8_t*>(at);
  const bool refused = (failing_hook_calls & 1u) != 0;
  failing_hook_calls >>= 1;
  const bool lying = (lying_hook_calls & 1u) != 0;
  lying_hook_calls >>= 1;
  if (refused || hook_mode == HOOK_NO_MEMORY || len < 5 || len > 11 || std::memcmp(site, expect, len) != 0) return nullptr;
  if (hook_mode == HOOK_WRITE_FAILS) {
    site[0] ^= 0xff;  // someone else's write in between
    return nullptr;
  }
  auto* code = static_cast<uint8_t*>(FakeCodeNearGame(32));
  if (code == nullptr) return nullptr;
  std::memcpy(code, site, len);
  code[len] = 0xe9;
  const auto back = static_cast<int32_t>(reinterpret_cast<intptr_t>(site + len) - reinterpret_cast<intptr_t>(code + len + 5));
  std::memcpy(code + len + 1, &back, 4);
  uint8_t* way_in = code + 16;
  way_in[0] = 0x48;
  way_in[1] = 0xb8;
  std::memcpy(way_in + 2, &fn, 8);
  way_in[10] = 0xff;
  way_in[11] = 0xe0;
  if (lying) return code;
  const auto in = static_cast<int32_t>(reinterpret_cast<intptr_t>(way_in) - reinterpret_cast<intptr_t>(site + 5));
  site[0] = 0xe9;
  std::memcpy(site + 1, &in, 4);
  FlushInstructionCache(GetCurrentProcess(), site, len);
  return code;
}

static LoaderApi MakeApi(const char* plugin_dir, uintptr_t game_hi) {
  return {
      .api_version = LOADER_API_VERSION,
      .engine_version = "test",
      .game_lo = GAME_LO,
      .game_hi = game_hi,
      .plugin_dir = plugin_dir,
      .log = &FakeLog,
      .patch = &FakePatch,
      .hook = &FakeHook,
      .code_near_game = &FakeCodeNearGame,
  };
}

// The two write tasks' executes behind the five bytes of their hooks, as the game file holds them (hooks.hpp
// UNIT_COPY_CODE_RANGES; elf_sites_test compares both with the game file): a fake game that holds them passes the unit
// copy row's code check. The three copy calls are at 0x3e of the first and at 0x2f and 0x6a of the second.
inline constexpr std::array<uint8_t, 0x58> SOLDIER_WRITE_CODE = {
    0x53, 0x50, 0x49, 0x89, 0xfe, 0x41, 0x8b, 0x6e, 0x30, 0x41, 0x3b, 0x6e, 0x34, 0x74, 0x3c, 0x49,
    0x8b, 0x5e, 0x40, 0x41, 0xbf, 0x88, 0x00, 0x00, 0x00, 0x66, 0x90, 0x48, 0x8b, 0x03, 0x48, 0x8b,
    0x4b, 0x08, 0x89, 0xea, 0x48, 0x8b, 0x49, 0x08, 0x48, 0x8b, 0x34, 0xd1, 0x4c, 0x01, 0xfe, 0x8b,
    0x50, 0x74, 0x89, 0xef, 0x2b, 0x7b, 0x10, 0x0f, 0xaf, 0xfa, 0x48, 0x03, 0x78, 0x78, 0xe8, 0x08,
    0xd2, 0xeb, 0xfc, 0xff, 0xc5, 0x41, 0x3b, 0x6e, 0x34, 0x75, 0xd0, 0x31, 0xc0, 0x48, 0x83, 0xc4,
    0x08, 0x5b, 0x41, 0x5e, 0x41, 0x5f, 0x5d, 0xc3,
};
inline constexpr std::array<uint8_t, 0x83> RIGID_WRITE_CODE = {
    0x53, 0x50, 0x8b, 0x6f, 0x30, 0x44, 0x8b, 0x7f, 0x34, 0x44, 0x39, 0xfd, 0x74, 0x68, 0x4c, 0x8b,
    0x77, 0x40, 0x49, 0x8b, 0x1e, 0x48, 0x8b, 0x83, 0xd0, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x34, 0xe8,
    0x48, 0x8b, 0x43, 0x78, 0x8b, 0x53, 0x74, 0x89, 0xd7, 0x0f, 0xaf, 0xfd, 0x48, 0x01, 0xc7, 0xe8,
    0x47, 0xcc, 0xeb, 0xfc, 0x8d, 0x6d, 0x01, 0x44, 0x39, 0xfd, 0x74, 0x3a, 0x66, 0x66, 0x66, 0x66,
    0x66, 0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00, 0x49, 0x8b, 0x06, 0x89, 0xe9,
    0x48, 0x8b, 0x93, 0xd0, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x34, 0xca, 0x48, 0x8b, 0x48, 0x78, 0x8b,
    0x50, 0x74, 0x89, 0xd7, 0x0f, 0xaf, 0xfd, 0x48, 0x01, 0xcf, 0xe8, 0x0c, 0xcc, 0xeb, 0xfc, 0xff,
    0xc5, 0x41, 0x39, 0xef, 0x75, 0xd5, 0x31, 0xc0, 0x48, 0x83, 0xc4, 0x08, 0x5b, 0x41, 0x5e, 0x41,
    0x5f, 0x5d, 0xc3,
};

// The game's whole range, committed with `protect`; false when another mapping is there.
static bool ReserveGame(DWORD protect) {
  return VirtualAlloc(reinterpret_cast<void*>(GAME_LO), GAME_RESERVE_END - GAME_LO, MEM_RESERVE | MEM_COMMIT, protect)
         != nullptr;
}

// A fake for a game function at its own address in the reserved range: mov rax, target; jmp rax.
static void WriteJump(uintptr_t address, void* target) {
  auto* code = reinterpret_cast<uint8_t*>(address);
  code[0] = 0x48;
  code[1] = 0xb8;
  std::memcpy(code + 2, &target, sizeof(target));
  code[10] = 0xff;
  code[11] = 0xe0;
}

// The loader's rewrite of the game's stack-check reads (fs:0x28 -> gs:0x28): 64 REX.W (mov | xor | sub | cmp)
// r64, [disp32] with disp32 0x28; the generator's windows hold the result.
static int ApplyStackRule(uint8_t* begin, const uint8_t* end) {
  int rewritten = 0;
  for (uint8_t* p = begin; p + 9 <= end; ++p) {
    if (p[0] != 0x64 || (p[1] & 0xf8) != 0x48) continue;
    if (p[2] != 0x8b && p[2] != 0x33 && p[2] != 0x2b && p[2] != 0x3b) continue;
    if ((p[3] & 0xc7) != 0x04 || p[4] != 0x25 || p[5] != 0x28 || p[6] != 0 || p[7] != 0 || p[8] != 0) continue;
    p[0] = 0x65;
    ++rewritten;
  }
  return rewritten;
}

// The loader's function behind the game's square root import, as the tests' loader has it: in this exe's image, with
// sqrtss's result for every input (the plugin's game code row probes it before it writes the import's call sites).
static float ATTILA64_GAME_CALL LoaderSqrt(float value) noexcept {
  return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(value)));
}

// A test that needs the game's file and did not run (build.ps1 reports it as SKIPPED, not as a pass).
inline constexpr int EXIT_SKIPPED = 77;

// The game ELF's load segments as mapped into the reserved range (ReserveGame).
struct GameImage {
  uintptr_t end = 0;
  uintptr_t writable_lo = 0;  // the load segment the game writes: its data
  uintptr_t writable_hi = 0;
};

// The game ELF at `path` copied to its load addresses, with the loader's stack-check rewrite and the square root
// import's slot bound to LoaderSqrt (the loader binds every import before it loads a plugin). EXIT_SKIPPED when the
// file cannot be opened, 1 when it cannot be read or a segment lies outside the range, else 0.
static int MapGameElf(const wchar_t* path, GameImage* image) {
  HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  LARGE_INTEGER size = {};
  if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &size)) {
    std::printf("SKIPPED: the game ELF could not be opened (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  std::vector<uint8_t> elf(static_cast<size_t>(size.QuadPart));
  DWORD got = 0;
  for (size_t offset = 0; offset < elf.size(); offset += got) {
    const auto chunk = static_cast<DWORD>(std::min<size_t>(elf.size() - offset, 1 << 24));
    if (!ReadFile(file, elf.data() + offset, chunk, &got, nullptr) || got == 0) {
      std::printf("FAIL: reading the game ELF (error %lu)\n", GetLastError());
      CloseHandle(file);
      return 1;
    }
  }
  CloseHandle(file);

  // ELF64 program headers: e_phoff at 0x20, e_phentsize 0x36, e_phnum 0x38; p_type, p_flags 4, p_offset 8, p_vaddr 16,
  // p_filesz 32, p_memsz 40.
  const auto field = [&]<typename T>(size_t offset) {
    T value = {};
    if (offset + sizeof(T) <= elf.size()) {
      std::memcpy(&value, elf.data() + offset, sizeof(T));
    }
    return value;
  };
  const auto program_headers = field.operator()<uint64_t>(0x20);
  for (uint16_t index = 0; index < field.operator()<uint16_t>(0x38); ++index) {
    const size_t header = program_headers + (index * size_t{field.operator()<uint16_t>(0x36)});
    if (field.operator()<uint32_t>(header) != 1) continue;  // PT_LOAD
    const auto offset = field.operator()<uint64_t>(header + 8);
    const auto address = field.operator()<uint64_t>(header + 16);
    const auto file_bytes = field.operator()<uint64_t>(header + 32);
    const auto memory_bytes = field.operator()<uint64_t>(header + 40);
    if (address < GAME_LO || address + memory_bytes > GAME_RESERVE_END || offset + file_bytes > elf.size()) {
      std::printf("FAIL: load segment %#llx + %#llx outside the game range or the file\n", address, memory_bytes);
      return 1;
    }
    std::memcpy(reinterpret_cast<void*>(address), elf.data() + offset, file_bytes);
    image->end = std::max<uintptr_t>(image->end, address + memory_bytes);
    if ((field.operator()<uint32_t>(header + 4) & 2) != 0) {  // PF_W
      image->writable_lo = address;
      image->writable_hi = address + memory_bytes;
    }
  }
  const int rewritten = ApplyStackRule(reinterpret_cast<uint8_t*>(GAME_LO), reinterpret_cast<const uint8_t*>(image->end));
  const auto loader_sqrt = reinterpret_cast<uintptr_t>(&LoaderSqrt);
  std::memcpy(reinterpret_cast<void*>(uintptr_t{SQRT_GOT}), &loader_sqrt, sizeof(loader_sqrt));
  std::printf("  mapped %#llx..%#llx, %d stack-check reads rewritten\n", uint64_t{GAME_LO}, uint64_t{image->end}, rewritten);
  return 0;
}

// Every tweak object of tweaks.h in the reserved game range, as the game builds it: its type's table pointer, its
// name as a counted UTF-16 string, its default.
static void WriteTweakObjects() {
  static std::vector<std::u16string> names;  // the objects point into these
  names.clear();
  names.reserve(TWEAKS.size());
  for (const TweakEntry& entry : TWEAKS) {
    if (entry.object == 0) continue;
    const TweakKind& kind = TWEAK_KINDS[entry.type];
    auto* object = reinterpret_cast<uint8_t*>(uintptr_t{entry.object});
    const std::string_view narrow = entry.name;
    const std::u16string& name = names.emplace_back(narrow.begin(), narrow.end());
    const uint64_t table = kind.table;
    const auto length = static_cast<uint32_t>(name.size());
    const char16_t* units = name.data();
    std::memcpy(object, &table, sizeof(table));
    std::memcpy(object + TWEAK_NAME_LENGTH_OFFSET, &length, sizeof(length));
    std::memcpy(object + TWEAK_NAME_UNITS_OFFSET, &units, sizeof(units));
    std::memcpy(object + kind.value_offset, &entry.default_bits, kind.value_bytes);
  }
}

// The loader's five guards of the game's parallel effect update, as its own entry hooks leave them (their targets in
// this exe's image: the tests' loader), and the game's read of the flag. Once per game image: a second call would hook
// the hooks.
static void WriteLoaderGuards() {
  for (const uintptr_t entry : EFFECT_GUARD_ENTRIES) {
    Expect(FakeHook(entry, reinterpret_cast<const uint8_t*>(entry), 5, reinterpret_cast<void*>(&FakeLog)) != nullptr,
           "the fake loader hooks an effect guard entry");
  }
  std::memcpy(reinterpret_cast<void*>(EFFECT_FLAG_READ_ADDRESS), EFFECT_FLAG_READ.data(), EFFECT_FLAG_READ.size());
}

// Every register a mid-function site can see or change, for a test bed (WriteMidBed).
struct Registers {
  // By register number: rax, rcx, rdx, rbx, rsp (stored only), rbp, rsi, rdi, r8-r15.
  std::array<uint64_t, 16> gpr = {};
  uint64_t flags = 0;
  // What the bed's tail stored for the test (a site's memory writes).
  uint64_t slot = 0;
  uint64_t pushed = 0;
  // The two qwords right below the site's rsp (the System V red zone), which the bed fills with in's rdi.
  std::array<uint64_t, 2> red_zone = {};
  std::array<std::array<uint8_t, 16>, 16> xmm = {};

  bool operator==(const Registers&) const = default;
};
static_assert(offsetof(Registers, flags) == 0x80 && offsetof(Registers, slot) == 0x88 && offsetof(Registers, pushed) == 0x90
              && offsetof(Registers, red_zone) == 0x98 && offsetof(Registers, xmm) == 0xa8);
using MidBed = void(ATTILA64_GAME_CALL*)(const Registers* in, Registers* out);
inline constexpr size_t MID_BED_CAPACITY = 0x340;  // without the site's bytes and the tail

// A test bed for a mid-function site, written at `code`: a function that loads every register and the flags from *in,
// writes rdi into the red zone, runs the site, and stores them all to *out with the red zone as the site left it (from
// below it, flags first: nothing in between changes one). The site is `site_bytes`
// right there; or, with `site_at` not 0, code elsewhere that the bed jumps to and that comes back with a jump to
// *capture. `reserve`: stack bytes below the bed's own frame (the stub at another stack alignment; room for a site's
// own [rsp + x] store). `site_stack`: what the site's instructions leave on the stack. `tail`: code run once the
// registers are stored, with rax = out and rsp as the site left it; it must take the site's stack bytes off again.
// Returns the site's address.
static uintptr_t WriteMidBed(uint8_t* code, std::span<const uint8_t> site_bytes, uintptr_t site_at, uint32_t reserve,
                             uint32_t site_stack, std::span<const uint8_t> tail, uintptr_t* capture) {
  uint8_t* start = code;
  const auto emit = [&](std::initializer_list<uint8_t> bytes) { code = std::copy(bytes.begin(), bytes.end(), code); };
  const auto emit_value = [&](uint64_t value, size_t size) {
    std::memcpy(code, &value, size);
    code += size;
  };
  // `opcode` with [`base` + displacement] and register `number` (a general or an xmm one).
  const auto emit_access = [&](bool wide, std::initializer_list<uint8_t> opcode, uint8_t number, uint8_t base, size_t displacement) {
    if (wide || number >= 8) {
      emit({static_cast<uint8_t>(0x40 | (wide ? 0x08 : 0) | ((number >= 8) ? 0x04 : 0))});
    }
    emit(opcode);
    emit({static_cast<uint8_t>(0x80 | ((number & 7) << 3) | base)});
    emit_value(displacement, 4);
  };
  constexpr uint8_t RAX = 0;
  constexpr uint8_t RCX = 1;
  constexpr uint8_t RSP = 4;
  constexpr uint8_t RDI = 7;
  emit({0x53, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x56});  // push rbx, rbp, r12-r15; push rsi (out)
  emit({0x48, 0x81, 0xec});                                                  // sub rsp, reserve
  emit_value(reserve, 4);
  for (uint8_t number = 0; number < 16; ++number) {
    emit_access(false, {0x0f, 0x10}, number, RDI, offsetof(Registers, xmm) + (16 * number));  // movups xmm, [rdi + ..]
  }
  emit({0xff, 0xb7});  // push qword ptr [rdi + flags]; popfq
  emit_value(offsetof(Registers, flags), 4);
  emit({0x9d});
  for (const uint8_t number : {0, 1, 2, 3, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 7}) {
    emit_access(true, {0x8b}, number, RDI, 8 * number);  // mov reg, [rdi + ..]; rdi last
  }
  emit({0x48, 0x89, 0x7c, 0x24, 0xf8, 0x48, 0x89, 0x7c, 0x24, 0xf0});  // mov [rsp - 8], rdi; mov [rsp - 16], rdi
  uintptr_t site = reinterpret_cast<uintptr_t>(code);
  if (site_at == 0) {
    code = std::copy(site_bytes.begin(), site_bytes.end(), code);
  } else {
    site = site_at;
    emit({0xe9});  // jmp site_at
    emit_value(site_at - (reinterpret_cast<uintptr_t>(code) + 4), 4);
  }
  *capture = reinterpret_cast<uintptr_t>(code);
  emit({0x48, 0x8d, 0x64, 0x24, 0x80});        // lea rsp, [rsp - 0x80]
  emit({0x9c, 0x50, 0x48, 0x8b, 0x84, 0x24});  // pushfq; push rax; mov rax, [rsp + 16 + 0x80 + site_stack + reserve] (out)
  emit_value(16 + 0x80 + site_stack + reserve, 4);
  for (const uint8_t number : {1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}) {
    emit_access(true, {0x89}, number, RAX, 8 * number);  // mov [rax + ..], reg
  }
  for (uint8_t number = 0; number < 16; ++number) {
    emit_access(false, {0x0f, 0x11}, number, RAX, offsetof(Registers, xmm) + (16 * number));  // movups [rax + ..], xmm
  }
  emit({0x8f, 0x80, 0, 0, 0, 0});  // pop qword ptr [rax]: the site's rax
  emit({0x8f, 0x80});              // pop qword ptr [rax + flags]
  emit_value(offsetof(Registers, flags), 4);
  emit({0x48, 0x8b, 0x4c, 0x24, 0x78});  // mov rcx, [rsp + 0x78]; mov [rax + red_zone], rcx
  emit_access(true, {0x89}, RCX, RAX, offsetof(Registers, red_zone));
  emit({0x48, 0x8b, 0x4c, 0x24, 0x70});  // mov rcx, [rsp + 0x70]; mov [rax + red_zone + 8], rcx
  emit_access(true, {0x89}, RCX, RAX, offsetof(Registers, red_zone) + 8);
  emit({0x48, 0x8d, 0xa4, 0x24, 0x80, 0x00, 0x00, 0x00});  // lea rsp, [rsp + 0x80]
  emit_access(true, {0x89}, RSP, RAX, 8 * RSP);            // mov [rax + ..], rsp
  code = std::copy(tail.begin(), tail.end(), code);
  emit({0x48, 0x81, 0xc4});  // add rsp, reserve
  emit_value(reserve, 4);
  emit({0x58, 0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5d, 0x5b, 0xc3});  // pop rax (out), r15-r12, rbp, rbx; ret
  FlushInstructionCache(GetCurrentProcess(), start, static_cast<size_t>(code - start));
  return site;
}

// A bed's tail for the sprite site: the float the game's own next instruction stored at [rsp + 0xb0], into the bed's
// record. mov ecx, [rsp + 0xb0]; mov [rax + slot], rcx
inline constexpr std::array<uint8_t, 14> SPRITE_BED_TAIL = {0x8b, 0x8c, 0x24, 0xb0, 0x00, 0x00, 0x00,
                                                            0x48, 0x89, 0x88, 0x88, 0x00, 0x00, 0x00};

// One loaded copy of the plugin DLL (a copy at another path is another module with its own globals).
struct Plugin {
  int (*init)(const LoaderApi*) = nullptr;
  void (*game_started)(const LoaderApi*) = nullptr;
  Block* block = nullptr;
};

// The DLL loaded and its three exports found; all nullptr (and a failure) otherwise.
static Plugin LoadPlugin(const wchar_t* dll_path) {
  // A crash in the plugin's code, a freed copy's included, ends this test with its exit code and no Windows Error
  // Reporting window on the user's screen, also when build.ps1 -Test runs it (child processes inherit the error mode).
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  WerSetFlags(WER_FAULT_REPORTING_NO_UI);
  HMODULE dll = LoadLibraryW(dll_path);
  if (dll == nullptr) {
    // Why, for the log: a copy still held by a scanner, no memory, a missing import.
    std::printf("  LoadLibraryW failed: error %lu\n", GetLastError());
  }
  Expect(dll != nullptr, "the plugin DLL loads");
  if (dll == nullptr) return {};
  const auto block_export = reinterpret_cast<BlockExportFn>(GetProcAddress(dll, BLOCK_EXPORT));
  Plugin plugin = {
      .init = reinterpret_cast<int (*)(const LoaderApi*)>(GetProcAddress(dll, "attila64_plugin_init")),
      .game_started = reinterpret_cast<void (*)(const LoaderApi*)>(GetProcAddress(dll, "attila64_plugin_game_started")),
      .block = (block_export != nullptr) ? block_export() : nullptr,
  };
  if (plugin.init == nullptr || plugin.game_started == nullptr || plugin.block == nullptr) {
    Expect(false, "the plugin DLL has its three exports");
    return {};
  }
  return plugin;
}

// Every place of a loaded copy's sections that holds `bytes` (a table or a constant of its own), and a write there.
static std::vector<uint8_t*> FindInCopy(const Plugin& plugin, const void* bytes, size_t size) {
  std::vector<uint8_t*> found;
  HMODULE module = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(plugin.init), &module);
  auto* base = reinterpret_cast<uint8_t*>(module);
  const auto* headers =
      reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
  const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(headers);
  for (WORD index = 0; index < headers->FileHeader.NumberOfSections; ++index, ++section) {
    if (section->Misc.VirtualSize < size) continue;
    uint8_t* begin = base + section->VirtualAddress;
    uint8_t* end = begin + section->Misc.VirtualSize;
    for (uint8_t* at = begin; at + size <= end; ++at) {
      at = static_cast<uint8_t*>(std::memchr(at, *static_cast<const uint8_t*>(bytes), end - size - at + 1));
      if (at == nullptr) break;
      if (std::memcmp(at, bytes, size) == 0) {
        found.push_back(at);
      }
    }
  }
  return found;
}
static void WriteCopy(uint8_t* at, const void* bytes, size_t size) {
  DWORD protection = 0;
  VirtualProtect(at, size, PAGE_EXECUTE_READWRITE, &protection);
  std::memcpy(at, bytes, size);
  VirtualProtect(at, size, protection, &protection);
  FlushInstructionCache(GetCurrentProcess(), at, size);
}

// One kernel32 import of a loaded copy of the plugin pointed at `stand_in`: the copy's import address table holds
// kernel32's function, as the loader resolved it. False when the copy does not import it.
static bool SwapImport(const Plugin& plugin, const char* name, void* stand_in) {
  HMODULE module = nullptr;
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(plugin.init), &module)
      == FALSE) {
    return false;
  }
  auto* image = reinterpret_cast<uint8_t*>(module);
  const auto* headers =
      reinterpret_cast<const IMAGE_NT_HEADERS*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
  const IMAGE_DATA_DIRECTORY& imports = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  const auto resolved = reinterpret_cast<uintptr_t>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), name));
  bool swapped = false;
  for (const auto* library = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(image + imports.VirtualAddress);
       resolved != 0 && library->Name != 0; ++library) {
    for (auto* entry = reinterpret_cast<uintptr_t*>(image + library->FirstThunk); *entry != 0; ++entry) {
      if (*entry != resolved) continue;
      DWORD protection = 0;
      VirtualProtect(entry, sizeof(*entry), PAGE_READWRITE, &protection);
      *entry = reinterpret_cast<uintptr_t>(stand_in);
      VirtualProtect(entry, sizeof(*entry), protection, &protection);
      swapped = true;
    }
  }
  return swapped;
}

// The plugin pins its module at init (the loader never unloads a plugin). A test's copy per case runs with this
// stand-in behind its GetModuleHandleExW import (LoadUnpinnedPlugin), which leaves the pin out, so that CaseCopy frees
// the copy at the case's end: a loaded copy charges its writable image (about 91 MiB, mostly zero pages) to the
// process's commit, and soldier_pool_test's 408 pinned copies held 37 GiB, so a busy PC's commit limit refused an
// allocation of the test's own (std::bad_alloc, an abort). The freed copies are also the test of failed_check.hpp's
// park wait: an ender thread that has not reached its wait when its copy is freed starts in freed code (patcher_test
// ended with 0xC0000005 in every run without that wait).
static BOOL WINAPI UnpinnedModuleHandle(DWORD flags, LPCWSTR name, HMODULE* module) {
  if ((flags & GET_MODULE_HANDLE_EX_FLAG_PIN) != 0) {
    flags = (flags & ~GET_MODULE_HANDLE_EX_FLAG_PIN) | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
  }
  return GetModuleHandleExW(flags, name, module);
}

// LoadPlugin for a copy that a CaseCopy holds: the copy's pin left out.
static Plugin LoadUnpinnedPlugin(const wchar_t* dll_path) {
  const Plugin plugin = LoadPlugin(dll_path);
  Expect(plugin.init == nullptr
             || SwapImport(plugin, "GetModuleHandleExW", reinterpret_cast<void*>(&UnpinnedModuleHandle)),
         "the copy's GetModuleHandleExW import is the stand-in that leaves the pin out");
  return plugin;
}

// The init of each copy whose thread could not be parked at its case's end (a full processor): that thread still runs the
// copy's code, so the copy stays loaded.
static std::vector<uintptr_t> kept_copies;

// A case's copy of the plugin DLL (LoadUnpinnedPlugin) and its init's result (-1: not loaded), freed when the case's
// scope ends. It has one owner: a helper that returns what its case saw moves the copy out with it, so that the copy
// stays loaded while the caller still calls it. A copy whose battle core is active stays loaded: its watchdog timer,
// armed then, calls the copy's code. (The plugin's threads of its own, the node clears pool and the particle
// sums' thread, need their row in and its code check passed at the game's start: no case that holds a CaseCopy has both.)
struct CaseCopy {
  Plugin plugin;
  int result;

  CaseCopy(const Plugin& loaded, int init_result) : plugin(loaded), result(init_result) {
    if (Logged("the failed-check ender is not parked")) {
      kept_copies.push_back(reinterpret_cast<uintptr_t>(plugin.init));
    }
  }
  CaseCopy(CaseCopy&& other) noexcept : plugin(std::exchange(other.plugin, Plugin{})), result(other.result) {}

  ~CaseCopy() {
    if (plugin.init == nullptr
        || ((plugin.block->core_status.load() >> CORE_STATE_SHIFT) & CORE_FIELD_MASK) == CORE_ACTIVE
        || std::ranges::find(kept_copies, reinterpret_cast<uintptr_t>(plugin.init)) != kept_copies.end()) {
      return;
    }
    constexpr DWORD BY_ADDRESS = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    const auto address = reinterpret_cast<LPCWSTR>(plugin.init);
    HMODULE module = nullptr;
    GetModuleHandleExW(BY_ADDRESS, address, &module);
    FreeLibrary(module);
    Expect(GetModuleHandleExW(BY_ADDRESS, address, &module) == FALSE,
           "the case's copy of the plugin DLL is unloaded at its end");
  }
};

// The rows whose hand-made stubs stand on held game code (sites.h HELD_RANGES), the game code row and the sprite shadows
// row, and the two rows that go in only on the game's code as read: the steady shadow maps and Soldiers Out of View.
inline constexpr uint32_t HELD_ROWS = [] {
  uint32_t rows = RowBit(ROW_STEADY_SHADOWS) | RowBit(ROW_SOLDIERS_OUT_OF_VIEW);
  for (const HeldRange& range : HELD_RANGES) {
    rows |= RowBit(static_cast<Row>(range.row));
  }
  return rows;
}();

// The plugin DLL's init and game start as the loader runs them, on a game image that holds every site's window and
// every tweak object (WriteTweakObjects) and the loader's effect guards (WriteLoaderGuards), with no route note beside
// the test and no ReShade.ini keys but, with `held_rows_off`, the HELD_ROWS' install keys 0 (an image without the
// game code those rows stand on): every other row with a site but the rows off by default goes in, and no patch site has
// other bytes to write. A hand-made stub's site is in with our jump, or only checked (its stub not built).
// `step_lane` and `split_lane`: what the battle step row's and the contact split row's checks of the game's code must
// find on this image (both rows' bits are in the build's default: NOT_USED_YET on the game's code); `hand_over_lane`
// the same for the hand-over row (its first point's bit is in the default too: NOT_USED_YET on the game's code).
static Plugin ExpectPluginDll(const LoaderApi& api, const wchar_t* dll_path, bool held_rows_off,
                              EngineState step_lane, EngineState split_lane, EngineState hand_over_lane) {
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return plugin;

  {
    const std::scoped_lock lock(log_mutex);
    log_lines.clear();
  }
  Expect(plugin.init(&api) == 0, "the plugin's init accepts the game");
  const Block* shared = plugin.block;
  Expect(shared->version == VERSION && shared->bytes == BlockBytes(VERSION), "the block's version and size");
  Expect(shared->status.load(std::memory_order_acquire) == STATUS_READY, "the block is READY after init");
  const uint32_t rows_off = (held_rows_off ? HELD_ROWS : 0) | ROWS_OFF_BY_DEFAULT;
  uint32_t rows = 0;
  for (const Site& site : SITES) {
    rows |= RowBit(static_cast<Row>(site.row)) & ~rows_off;
  }
  Expect(shared->rows_applied == rows && shared->rows_refused == rows_off, "every row with a site applied");
  // v2's initial values: the rows tried, the core default (no RenderCore key here), the battle core waiting, the render
  // core without its thread yet, the engine values waiting for the game's start, the other status words not built, the
  // scales neutral.
  bool scales_neutral = true;
  for (size_t scale = 0; scale < SCALE_COUNT; ++scale) {
    scales_neutral = scales_neutral && shared->scales[scale].load() == NEUTRAL_SCALES[scale];
  }
  Expect(shared->rows_tried == rows && shared->core_wanted.load() == CORE_WANTED_DEFAULT
             && shared->core_status.load() == (uint64_t{CORE_WAITING} << CORE_STATE_SHIFT)
             && shared->render_core_status.load() == (uint32_t{CORE_NO_THREAD} << CORE_STATE_SHIFT)
             && shared->engine_status.load()
                    == ((uint32_t{step_lane} << ENGINE_STEP_SHIFT) | (uint32_t{split_lane} << ENGINE_SPLIT_SHIFT)
                        | (uint32_t{hand_over_lane} << ENGINE_HAND_OVER_SHIFT))
             && shared->tweaks_status.load() == TWEAKS_PENDING && shared->tweak_count == 0 && shared->tweaks == nullptr
             && shared->notices.load() == 0 && shared->scales_active.load() == 0 && scales_neutral
             && NEUTRAL_SCALES[SCALE_SPRITE_DISTANCE] == 0.0f && NEUTRAL_SCALES[SCALE_DEAD_UNITS] == 1.0f,
         "v2's initial values");
  Expect(Logged("renodx_attila64 2: game build ok") && Logged(", graphics ") && Logged("renodx_attila64: loader frame cap: ")
             && Logged("Changes drawing, sound memory and CPU core use only; battles, replays and multiplayer stay the same.")
             && Logged("PACK_ENTRY 0x3416d50: applied") && Logged("VIEW_DRAW_ENTRY 0x33f6120: applied")
             && Logged("STEP_ENTRY 0xbb4e00: applied") && Logged("renodx_attila64: shadow map: game's size")
             && Logged(held_rows_off
                           ? "rows: bone flush on, pass draw on, battle core on, unit lod on, model detail on, shadow map on, "
                             "grass on, grass cells on, campaign trees on, sprites on, game code off, parallel effects on, "
                             "battle step on, contact split on, sprite shadows off, soldier parts on, hand over on, "
                             "animation pages on"
                           : "rows: bone flush on, pass draw on, battle core on, unit lod on, model detail on, shadow map on, "
                             "grass on, grass cells on, campaign trees on, sprites on, game code on, parallel effects on, "
                             "battle step on, contact split on, sprite shadows on, soldier parts on, hand over on, "
                             "animation pages on")
             && Logged("EFFECT_WALK_ENTRY 0x32fbf60: applied")
             && Logged("renodx_attila64: site CONTACT_ENTRY 0x5df300: applied")
             && Logged("renodx_attila64: parallel effects mode Off (ini EffectsMode)"),
         "the init lines");
  // The rows line follows the Row enum and the sites table (a later row needs no edit here): one entry per row, "on"
  // for a row with a site, "off" for the row whose install key is 0 here and "-" for a row without a site. The
  // rows' words up to this build's last row are in the init lines above.
  const bool rows_line_follows_the_tables = [rows, rows_off] {
    constexpr std::string_view LINE_START = "renodx_attila64: rows: ";
    const std::shared_lock lock(log_mutex);
    for (const std::string& line : log_lines) {
      std::string_view entries = line;
      if (!entries.starts_with(LINE_START)) continue;
      entries.remove_prefix(LINE_START.size());
      uint32_t row = 0;
      while (!entries.empty() && row < ROW_COUNT) {
        const size_t entry_end = std::min(entries.find(", "), entries.size());
        std::string_view state = " -";
        if (((rows >> row) & 1u) != 0) {
          state = " on";
        } else if (((rows_off >> row) & 1u) != 0) {
          state = " off";
        }
        if (!entries.substr(0, entry_end).ends_with(state)) return false;
        entries.remove_prefix(std::min(entry_end + std::string_view(", ").size(), entries.size()));
        ++row;
      }
      return entries.empty() && row == ROW_COUNT;
    }
    return false;
  }();
  Expect(rows_line_follows_the_tables, "the rows line: an entry per row, on for each row with a site");
  // The sound guard row writes its sites on the game's own code; on an image without it the row stands aside, in with
  // its sites only checked: one of the two lines, never both.
  const bool sound_guard_in = Logged("renodx_attila64: sound guard: in (5 sites), relay ");
  Expect(sound_guard_in != Logged("renodx_attila64: sound guard: game code at "),
         "the sound guard row: its relay's line, or its stand-aside line");
  // The step pieces row the same: its relay on the game's own code, else its site only checked.
  const bool step_pieces_in = Logged("renodx_attila64: step pieces first: on (relay 0x");
  Expect(step_pieces_in != Logged("renodx_attila64: step pieces first: off (init: "),
         "the step pieces row: its relay's line, or the line of other game code");
  size_t sites_in = 0;
  constexpr std::array<uint8_t, 2> CALL_OPCODE = {0xff, 0x15};  // call qword ptr [rip + disp32]
  constexpr std::array<uint8_t, 2> JUMP_OPCODE = {0xff, 0x25};  // jmp qword ptr [rip + disp32]: a jump entry form's
  // A written list sort window's head (rigid_pool::REWRITTEN_SORT_HEAD): call qword ptr [rip + 2]; jmp short +8.
  constexpr std::array<uint8_t, 8> SORT_WINDOW_HEAD = {0xff, 0x15, 0x02, 0x00, 0x00, 0x00, 0xeb, 0x08};
  MEMORY_BASIC_INFORMATION plugin_code = {};
  VirtualQuery(reinterpret_cast<const void*>(plugin.init), &plugin_code, sizeof(plugin_code));
  for (const Site& site : SITES) {
    // A rewrite in place (the game code row's patches) is written by its row's step, like a call site.
    const auto code_patch = std::ranges::find(CODE_PATCHES, site.label, &CodePatch::label);
    const bool rewritten = code_patch != CODE_PATCHES.end();
    // Without a key nothing is written at these kinds but the two relays' sites: the site is in with the game's bytes.
    const bool relay_site = (site.row == ROW_SOUND_GUARD && sound_guard_in)
                            || (site.row == ROW_STEP_PIECES_FIRST && step_pieces_in);
    const bool shadow_length = (site.label == LABEL_SHADOW_LENGTH_UNDER);
    const bool only_checked =
        ((site.kind == SITE_PATCH && !rewritten && !relay_site && !shadow_length) || site.kind == SITE_CHECK || site.kind == SITE_DATA);
    char applied_line[96];
    std::snprintf(applied_line, sizeof(applied_line), "renodx_attila64: site %s %#x: applied%s", LABEL_WORDS[site.label],
                  site.address, (only_checked ? " (game's bytes kept)" : ""));
    // A hand-made stub's site that is not written says why, in full: its row's install key 0, the builder's own key
    // not 1, or (the game code row) no stub of its own, or its stub's own key 0. A list sort window is
    // written: no ReShade.ini here is no key, and without a key the sort is on (OBJECT_LIST_SORT_DEFAULT), so a window
    // that is not has no words here.
    // A row off by default (ROWS_OFF_BY_DEFAULT) has no install key here: its sites stay out, like a held row's.
    const bool off_by_default = (ROWS_OFF_BY_DEFAULT & RowBit(static_cast<Row>(site.row))) != 0;
    const char* unwritten_words = "checked (check only)";
    if (held_rows_off || off_by_default) {
      unwritten_words = "skipped (OFF)";
    } else if (site.label == LABEL_SHADOW_BUILD) {
      unwritten_words = "checked (SpriteShadowBuild not 1)";
    } else if (game_code::STUBS[game_code::STUB_FORM_SSE2][site.label].key != game_code::STUB_KEY_NONE) {
      unwritten_words = "checked (value 0)";
    }
    char unwritten_line[112];
    std::snprintf(unwritten_line, sizeof(unwritten_line), "renodx_attila64: site %s %#x: %s", LABEL_WORDS[site.label],
                  site.address, unwritten_words);
    const bool held_row_site = ((site.kind == SITE_CHECK || site.row == ROW_STEADY_SHADOWS || site.row == ROW_SOLDIERS_OUT_OF_VIEW)
                                && (HELD_ROWS & RowBit(static_cast<Row>(site.row))) != 0);
    if ((site.kind == SITE_RAW_STUB || site.kind == SITE_CALL || site.kind == SITE_SLOT_CALL || rewritten || held_row_site
         || off_by_default)
        && !Logged(applied_line)) {
      Expect(Logged(unwritten_line)
                 && std::memcmp(reinterpret_cast<const void*>(uintptr_t{site.address}), site.window.data() + SITE_MARGIN,
                                site.length)
                        == 0,
             "a hand-made stub's site, call site, list sort window, check site of such a row, steady shadow maps' site or "
             "site of a row off by default that is not in keeps the game's bytes and says why");
      continue;
    }
    ++sites_in;
    Expect(Logged(applied_line) && !Logged(unwritten_line), "each site has its applied line");
    if (only_checked) {
      Expect(std::memcmp(reinterpret_cast<const void*>(uintptr_t{site.address}), site.window.data() + SITE_MARGIN, site.length) == 0,
             "each patch, check and data site keeps the game's bytes without a key");
    } else if (site.kind == SITE_SLOT_CALL) {
      const auto* written = reinterpret_cast<const uint8_t*>(uintptr_t{site.address});
      uintptr_t entry = 0;
      std::memcpy(&entry, written + SORT_WINDOW_HEAD.size(), sizeof(entry));
      MEMORY_BASIC_INFORMATION entry_code = {};
      Expect(std::memcmp(written, SORT_WINDOW_HEAD.data(), SORT_WINDOW_HEAD.size()) == 0
                 && VirtualQuery(reinterpret_cast<const void*>(entry), &entry_code, sizeof(entry_code)) != 0
                 && entry_code.AllocationBase == plugin_code.AllocationBase,
             "each written list sort window calls through its last 8 bytes, an address in the plugin's module");
    } else if (site.kind == SITE_CALL) {
      const bool jump_entry = FORM_JUMP_ENTRY[std::ranges::find(CALL_SITES, site.label, &CallSite::label)->form];
      Expect(std::memcmp(reinterpret_cast<const void*>(uintptr_t{site.address}),
                         (jump_entry ? JUMP_OPCODE : CALL_OPCODE).data(), CALL_OPCODE.size())
                 == 0,
             "each call site calls through a pointer slot (a jump entry form's jumps through it)");
    } else if (rewritten) {
      Expect(std::memcmp(reinterpret_cast<const void*>(uintptr_t{site.address}), code_patch->bytes.data(), site.length) == 0,
             "each rewrite in place holds its bytes");
    } else if (shadow_length) {
      Expect(std::memcmp(reinterpret_cast<const void*>(uintptr_t{site.address}), steady_shadows::POINT_SKIPPED.data(), site.length) == 0,
             "the shadow length's site is a no-op");
    } else if (relay_site) {
      int32_t rel32 = 0;
      std::memcpy(&rel32, reinterpret_cast<const void*>(uintptr_t{site.address}), sizeof(rel32));
      Expect(uintptr_t{site.address} + site.length + rel32 >= GAME_RESERVE_END,
             "each sound guard site's and the step pieces site's rel32 leads out of the game, to its relay");
    } else {
      Expect(*reinterpret_cast<const uint8_t*>(site.address) == 0xe9, "each hook and stub site jumps to ours");
    }
  }
  plugin.game_started(&api);
  // The count follows the sites table (a later site needs no edit here).
  char started[64];
  std::snprintf(started, sizeof(started), "game started: %zu sites unchanged", sites_in);
  Expect(shared->rows_changed.load() == 0 && Logged(started), "game start finds every site unchanged");
  // The hand-over row, in by default with its switch on: its init line, the task fetch's line at the game's start, a
  // code line only where this image is not the game's code, and no first call (no game code ran).
  const auto lines_with = [](const char* text) {
    const std::shared_lock lock(log_mutex);
    return std::ranges::count_if(log_lines,
                                 [text](const std::string& line) { return line.find(text) != std::string::npos; });
  };
  Expect(lines_with("hand-over: ") == ((hand_over_lane == ENGINE_CODE_DIFFERS) ? 3 : 2)
             && lines_with("renodx_attila64: hand-over: sites in (switch on, measure off)") == 1
             && lines_with("renodx_attila64: hand-over: task fetch ") == 1
             && lines_with("renodx_attila64: hand-over: game code differs (")
                    == ((hand_over_lane == ENGINE_CODE_DIFFERS) ? 1 : 0)
             && !Logged("CHECK_ENTRY: first call") && !Logged("TICK_ENTRY: first call")
             && !Logged("HANDOVER_POINT_1: first call") && !Logged("HANDOVER_POINT_2: first call")
             && !Logged("test key HandOverPoints"),
         "the hand-over row by default: its init line, one task fetch line, a code line only for other code, no call, "
         "no test key line");
  // Every engine value checked once and published; nothing restart-only without its key.
  char tweaks_line[96];
  std::snprintf(tweaks_line, sizeof(tweaks_line), "renodx_attila64: tweaks: %zu checked, %zu ok, 2 absent, restart-only: 0 applied",
                TWEAKS.size() - 2, TWEAKS.size() - 2);
  Expect(shared->tweaks_status.load(std::memory_order_acquire) == TWEAKS_READY && shared->tweak_count == TWEAKS.size()
             && shared->tweaks != nullptr && Logged(tweaks_line) && !Logged(": refused ("),
         "game start checks and publishes the engine values");
  const TweakSlot& effect_flag = shared->tweaks[tweaks::LOADER_FLAG_TWEAK];
  Expect(effect_flag.verdict == VERDICT_OK && effect_flag.value_address == 0
             && Logged("renodx_attila64: parallel effects: offered (loader guards in place)") && !Logged("not offered"),
         "game start offers the parallel effect flag behind the loader's guards");
  // The thread that runs the game's start is the render thread: captured once, with its own line.
  char render_thread[64];
  std::snprintf(render_thread, sizeof(render_thread), "renodx_attila64: render thread %lu", GetCurrentThreadId());
  const auto line_count = [] {
    const std::shared_lock lock(log_mutex);
    return log_lines.size();
  };
  const size_t lines_before = line_count();
  plugin.game_started(&api);
  const bool sites_and_fetch_lines_last = [] {
    const std::shared_lock lock(log_mutex);
    return log_lines.size() >= 2
           && std::string_view(log_lines[log_lines.size() - 2]).starts_with("renodx_attila64: game started: ")
           && std::string_view(log_lines.back()).starts_with("renodx_attila64: hand-over: task fetch ");
  }();
  // The square root sites' own line follows the sites line where init wrote them (the game's file, the game code row
  // in).
  // The sound guard's line comes before the sites line where its relay is in.
  // The soldier pool's two lines come before the sites line where init put its hook in (the game's file, the game
  // code row in). The image's static init has not run, so each start finds the pool object's first word not the
  // game's, says so and leaves the pool off without running its probe of the list sort (soldier_pool_test.cpp builds
  // the object and has the pool's cases).
  // The scenery pool the same: its rigid list's object is the first of its two that the start looks at. The
  // vegetation pool and the two detail pools the same.
  const bool pool_in = Logged("renodx_attila64: soldier pool: site 0x353dd70: applied");
  const bool scenery_in = Logged("renodx_attila64: scenery pool: site 0x33937a0: applied");
  const bool vegetation_in = Logged("renodx_attila64: vegetation pool: site 0x3542c30: applied");
  const bool decal_dirt_in = Logged("renodx_attila64: decal-dirt pool: site 0x3547020: applied");
  const bool billboard_in = Logged("renodx_attila64: billboard pool: site 0x3541130: applied");
  const size_t start_lines = 2 + (Logged("renodx_attila64: game started: sqrt sites ") ? 1 : 0)
                             + (Logged("renodx_attila64: sound guard: in, game code unchanged") ? 1 : 0)
                             + (step_pieces_in ? 1 : 0)
                             + (Logged("renodx_attila64: pose multiply: in, game code unchanged") ? 1 : 0)
                             + (pool_in ? 2 : 0) + (scenery_in ? 2 : 0)
                             + (vegetation_in ? 2 : 0) + (decal_dirt_in ? 2 : 0) + (billboard_in ? 2 : 0);
  Expect(pool_in == Logged("renodx_attila64: soldier pool: game code differs (0x52700d0+0x8)")
             && pool_in == Logged("renodx_attila64: soldier pool: not used after game start")
             && !Logged("renodx_attila64: soldier pool: list sort")
             && scenery_in == Logged("renodx_attila64: scenery pool: game code differs (0x525be78+0x8)")
             && scenery_in == Logged("renodx_attila64: scenery pool: not used after game start")
             && !Logged("renodx_attila64: scenery pool: probes")
             && vegetation_in == Logged("renodx_attila64: vegetation pool: game code differs (0x526ff08+0x8)")
             && vegetation_in == Logged("renodx_attila64: vegetation pool: not used after game start")
             && !Logged("renodx_attila64: vegetation pool: list sort")
             && decal_dirt_in == Logged("renodx_attila64: decal-dirt pool: game code differs (0x526fdd8+0x8)")
             && decal_dirt_in == Logged("renodx_attila64: decal-dirt pool: not used after game start")
             && !Logged("renodx_attila64: decal-dirt pool: probes")
             && billboard_in == Logged("renodx_attila64: billboard pool: game code differs (0x526ffa0+0x8)")
             && billboard_in == Logged("renodx_attila64: billboard pool: not used after game start")
             && !Logged("renodx_attila64: billboard pool: probes"),
         "the soldier pool, the scenery pool, the vegetation pool and the two detail pools: where init put a hook in, each start finds the pool object not built "
         "and leaves the pool off, without a probe of a list sort");
  Expect(sound_guard_in == Logged("renodx_attila64: sound guard: in, game code unchanged")
             && !Logged("changed after our init"),
         "game start finds the game code beside the sound guard unchanged, where its relay is in");
  Expect(step_pieces_in == Logged("renodx_attila64: step pieces first: in, game code unchanged"),
         "game start finds the game code the step pieces row stands on unchanged, where its relay is in");
  Expect(shared->render_core_status.load() == (uint32_t{CORE_WAITING} << CORE_STATE_SHIFT) && Logged(render_thread)
             && !Logged("render core:") && sites_and_fetch_lines_last && line_count() == lines_before + start_lines,
         "game start captures the render thread once: a second start logs only the sound guard's line, the step pieces row's, the pose "
         "multiply's line, the soldier pool's, the scenery pool's, the vegetation pool's and the two detail pools' two lines each, its sites line, the square root sites' line and the hand-over row's task fetch line (the "
         "engine values too)");
  return plugin;
}

}  // namespace twattila::attila64_plugin::test
