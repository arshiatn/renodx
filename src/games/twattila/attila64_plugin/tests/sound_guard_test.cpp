/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sound guard row without a game (sound_guard.hpp): the relay's bytes run against a fake mix that records its
// arguments (every skip and forward bound, the tail entry, every register), then the row's check and step on a fake
// image at the game's addresses that holds the five sites' windows and a fake mix: the six ranges' check with the
// image's own hashes, the null partition's bound, the step's refusals and its install, each patched site run.
// sound_guard_test.exe; exit code = failures.

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <span>
#include <string>
#include <vector>

#include "../hooks.hpp"
#include "../patcher.hpp"
#include "../sound_guard.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

// What the fake mix was called with, bit for bit, and where it returns to.
struct MixCall {
  uintptr_t source = 0;
  uintptr_t destination = 0;
  uint32_t start_bits = 0;
  uint32_t step_bits = 0;
  uint32_t frames = 0;
  uintptr_t return_address = 0;
  int calls = 0;
};
MixCall mix_call;
using MixFn = void(ATTILA64_GAME_CALL*)(uintptr_t source, uintptr_t destination, float start, float step,
                                        uint32_t frames) noexcept;
// A patched call site of the fake image, run as a function: the bytes behind the call return its number.
using SiteFn = uint32_t(ATTILA64_GAME_CALL*)(uintptr_t source, uintptr_t destination, float start, float step,
                                             uint32_t frames) noexcept;

__attribute__((noinline)) void ATTILA64_GAME_CALL FakeMix(uintptr_t source, uintptr_t destination, float start,
                                                          float step, uint32_t frames) noexcept {
  mix_call.source = source;
  mix_call.destination = destination;
  std::memcpy(&mix_call.start_bits, &start, sizeof(start));
  std::memcpy(&mix_call.step_bits, &step, sizeof(step));
  mix_call.frames = frames;
  mix_call.return_address = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
  ++mix_call.calls;
}

float FloatOf(uint32_t bits) {
  float value = 0.f;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

// Code memory out of a rel32's reach of the game, for the step's reach refusal.
void* FarCode(size_t /*bytes*/) noexcept {
  static void* far_page =
      VirtualAlloc(reinterpret_cast<void*>(0x200000000), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
  return far_page;
}
// Code memory 2 GB above the game that the relay's own jmp reaches the mix from and the first site's rel32 does not
// reach: the step's reach check of the sites alone.
inline constexpr uintptr_t SITE_FAR_RELAY = 0x836fa000;
void* SiteFarCode(size_t /*bytes*/) noexcept {
  static void* far_block =
      VirtualAlloc(reinterpret_cast<void*>(0x836f0000), 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
  return (far_block != nullptr) ? reinterpret_cast<void*>(SITE_FAR_RELAY) : nullptr;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain() {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  // Unbuffered: a case that ends the process (a wrong relay) keeps the FAIL lines printed before it.
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // First, before anything else can map there: the fake image is at the game's addresses.
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("FAIL: the game range 0x400000..0x527d000 is taken\n");
    return 1;
  }
  char exe_dir[MAX_PATH];
  GetModuleFileNameA(nullptr, exe_dir, MAX_PATH);
  *std::strrchr(exe_dir, '\\') = '\0';
  LoaderApi api = MakeApi(exe_dir, GAME_RESERVE_END);
  const auto at = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };
  const auto lines_with = [](const char* text) {
    const std::shared_lock lock(log_mutex);
    return std::ranges::count_if(log_lines,
                                 [text](const std::string& line) { return line.find(text) != std::string::npos; });
  };
  const auto clear_log = [] {
    const std::scoped_lock lock(log_mutex);
    log_lines.clear();
    loader_sites.clear();
  };

  // The relay alone, in code near the game, its jump aimed at a fake mix there (mov rax, FakeMix; jmp rax: the C++
  // function is out of a rel32's reach).
  auto* code = static_cast<uint8_t*>(api.code_near_game(0x1000));
  const auto mix_entry = reinterpret_cast<uintptr_t>(code);
  WriteJump(mix_entry, reinterpret_cast<void*>(&FakeMix));
  uint8_t* relay = code + 0x40;
  const auto relay_address = reinterpret_cast<uintptr_t>(relay);
  static uint8_t first_skip = 0;
  const auto first_skip_address = reinterpret_cast<uintptr_t>(&first_skip);
  std::ranges::copy(sound_guard::FillRelay(relay_address, mix_entry, first_skip_address), relay);
  FlushInstructionCache(GetCurrentProcess(), code, 0x1000);
  const auto call_relay = reinterpret_cast<MixFn>(relay);
  std::array<float, 16> source_buffer = {};
  std::array<float, 16> destination_buffer = {};
  const auto valid_source = reinterpret_cast<uintptr_t>(source_buffer.data());
  const auto valid_destination = reinterpret_cast<uintptr_t>(destination_buffer.data());
  constexpr uint32_t NEGATIVE_ZERO = 0x80000000;
  constexpr uint32_t SIGNALING_NAN = 0x7f812345;
  constexpr uint32_t QUIET_NAN = 0xffc54321;
  constexpr uint32_t FRAMES = 0x89abcdef;
  // One call through `entry`: whether the fake mix ran, exactly once and with these arguments, and what the
  // first-skip byte holds after it.
  struct Outcome {
    bool forwarded = false;
    bool arguments_kept = false;
    bool skipped_flag = false;
  };
  const auto run = [&](MixFn entry, uintptr_t source, uintptr_t destination, uint32_t start_bits, uint32_t step_bits) {
    mix_call = {};
    first_skip = 0;
    entry(source, destination, FloatOf(start_bits), FloatOf(step_bits), FRAMES);
    return Outcome{.forwarded = mix_call.calls == 1,
                   .arguments_kept = mix_call.calls == 1 && mix_call.source == source
                                     && mix_call.destination == destination && mix_call.start_bits == start_bits
                                     && mix_call.step_bits == step_bits && mix_call.frames == FRAMES,
                   .skipped_flag = first_skip == 1};
  };
  const auto forwards = [&](uintptr_t source, uintptr_t destination) {
    const Outcome outcome = run(call_relay, source, destination, NEGATIVE_ZERO, SIGNALING_NAN);
    return outcome.forwarded && outcome.arguments_kept && !outcome.skipped_flag;
  };
  const auto skips = [&](uintptr_t source, uintptr_t destination) {
    const Outcome outcome = run(call_relay, source, destination, NEGATIVE_ZERO, SIGNALING_NAN);
    return mix_call.calls == 0 && outcome.skipped_flag;
  };

  std::printf("  the relay\n");
  Expect(sound_guard::RELAY.size() == 37, "relay: 37 bytes");
  {
    // T1
    const Outcome first = run(call_relay, valid_source, valid_destination, NEGATIVE_ZERO, SIGNALING_NAN);
    const bool returned_to_caller =
        mix_call.return_address < relay_address || mix_call.return_address >= relay_address + sound_guard::RELAY.size();
    const Outcome second = run(call_relay, valid_source, valid_destination, QUIET_NAN, NEGATIVE_ZERO);
    Expect(first.forwarded && first.arguments_kept && second.forwarded && second.arguments_kept,
           "T1: valid buffers reach the mix with rdi, rsi, xmm0, xmm1 (-0.0 and NaN payloads) and edx bit for bit");
    Expect(returned_to_caller, "T1: the mix returns to the relay's caller, not into the relay (a jmp, no frame)");
    Expect(!first.skipped_flag && !second.skipped_flag, "T1: a forwarded call leaves the first-skip byte 0");
  }
  // T2-T5: one low pointer, the other one valid.
  Expect(skips(0, valid_destination), "T2: source 0 is skipped, the byte set");
  Expect(skips(valid_source, 0), "T3: destination 0 is skipped, the byte set");
  Expect(skips(0xffff, valid_destination), "T4: source 0xFFFF is skipped");
  Expect(skips(valid_source, 0xffff), "T4: destination 0xFFFF is skipped");
  Expect(skips(valid_source, 0x7000), "T5: destination 0x7000 (null + 7 x 4 x 1024) is skipped");
  // T6
  constexpr uintptr_t HIGH_ADDRESS = 0xffff800000000000;
  constexpr uintptr_t LOW_DWORD_SMALL = 0x100000020;
  Expect(forwards(0x10000, valid_destination), "T6: source 0x10000 is forwarded");
  Expect(forwards(valid_source, 0x10000), "T6: destination 0x10000 is forwarded");
  Expect(forwards(HIGH_ADDRESS, valid_destination), "T6: a source with the sign bit set is forwarded");
  Expect(forwards(valid_source, HIGH_ADDRESS), "T6: a destination with the sign bit set is forwarded");
  Expect(forwards(LOW_DWORD_SMALL, valid_destination), "T6: source 0x1_0000_0020 is forwarded (a 64-bit compare)");
  Expect(forwards(valid_source, LOW_DWORD_SMALL), "T6: destination 0x1_0000_0020 is forwarded (a 64-bit compare)");
  {
    // T7: a frameless thunk that jumps to the relay, as the game's tail-call site does.
    uint8_t* thunk = code + 0x80;
    thunk[0] = 0xe9;
    const auto displacement = static_cast<uint32_t>(relay_address - (reinterpret_cast<uintptr_t>(thunk) + 5));
    std::memcpy(thunk + 1, &displacement, sizeof(displacement));
    FlushInstructionCache(GetCurrentProcess(), thunk, 5);
    const auto call_thunk = reinterpret_cast<MixFn>(thunk);
    const Outcome skipped = run(call_thunk, 0, valid_destination, NEGATIVE_ZERO, SIGNALING_NAN);
    const bool skip_returned = mix_call.calls == 0 && skipped.skipped_flag;
    const Outcome forwarded = run(call_thunk, valid_source, valid_destination, NEGATIVE_ZERO, SIGNALING_NAN);
    Expect(skip_returned && forwarded.forwarded && forwarded.arguments_kept && !forwarded.skipped_flag,
           "T7: entered by a jmp from a frameless thunk, a skip returns to the thunk's caller and a forward reaches "
           "the mix");
  }
  {
    // T8: every register through a call of the relay. The forward path's mix is the game's own first instructions
    // (xorps xmm2, xmm2; mov edx, edx; lea rax, [rdi + rdx*4]) and a ret: what it writes, and nothing else, differs.
    constexpr std::array<uint8_t, 10> MIX_HEAD = {0x0f, 0x57, 0xd2, 0x89, 0xd2, 0x48, 0x8d, 0x04, 0x97, 0xc3};
    uint8_t* head = code + 0xc0;
    std::ranges::copy(MIX_HEAD, head);
    uint8_t* bed_relay = code + 0x100;
    std::ranges::copy(
        sound_guard::FillRelay(reinterpret_cast<uintptr_t>(bed_relay), reinterpret_cast<uintptr_t>(head), first_skip_address),
        bed_relay);
    uint8_t* bed = code + 0x200;
    constexpr std::array<uint8_t, 5> CALL = {0xe8, 0, 0, 0, 0};
    uintptr_t capture = 0;
    const uintptr_t call_site = WriteMidBed(bed, CALL, 0, 0x20, 0, {}, &capture);
    const auto displacement = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(bed_relay) - (call_site + CALL.size()));
    std::memcpy(at(call_site + 1), &displacement, sizeof(displacement));
    FlushInstructionCache(GetCurrentProcess(), code, 0x1000);
    constexpr size_t RAX = 0;
    constexpr size_t RDX = 2;
    constexpr size_t RSP = 4;
    constexpr size_t RSI = 6;
    constexpr size_t RDI = 7;
    Registers in;
    for (size_t number = 0; number < in.gpr.size(); ++number) {
      in.gpr[number] = 0x1111111111111111 * (number + 1);
      in.xmm[number].fill(static_cast<uint8_t>(0xa0 + number));
    }
    in.flags = 0x202;
    in.gpr[RDX] = 0xdddddddd00000003;
    const auto run_bed = [&](uintptr_t source, uintptr_t destination) {
      in.gpr[RDI] = source;
      in.gpr[RSI] = destination;
      Registers out;
      first_skip = 0;
      reinterpret_cast<MidBed>(bed)(&in, &out);
      return out;
    };
    const auto same_but = [&](const Registers& out, const Registers& expected) {
      bool same = out.xmm == expected.xmm;
      for (size_t number = 0; number < out.gpr.size(); ++number) {
        same = same && (number == RSP || out.gpr[number] == expected.gpr[number]);
      }
      return same;
    };
    const Registers skipped = run_bed(0x20, valid_destination);
    Registers skip_expected = in;
    skip_expected.gpr[RAX] = first_skip_address;
    Expect(first_skip == 1 && same_but(skipped, skip_expected),
           "T8: after a skip only rax (the byte's address) and the flags differ, of every general and xmm register");
    const Registers forwarded = run_bed(valid_source, valid_destination);
    Registers forward_expected = in;
    forward_expected.gpr[RAX] = valid_source + (4 * 3);
    forward_expected.gpr[RDX] = 3;
    forward_expected.xmm[2].fill(0);
    Expect(first_skip == 0 && same_but(forwarded, forward_expected),
           "T8: after a forward only what the mix writes differs (rax, rdx, xmm2, the flags)");
  }

  // The fake image: each site's window at its address, a fake mix at the mix's, and the ranges' hashes of the image's
  // own bytes, from this test's own FNV-1a loop.
  std::printf("  the row on a fake image\n");
  std::vector<Site> sound_sites;
  for (const Site& site : SITES) {
    if (site.row != ROW_SOUND_GUARD) continue;
    sound_sites.push_back(site);
    std::memcpy(at(site.address - SITE_MARGIN), site.window.data(), site.length + (2 * SITE_MARGIN));
  }
  WriteJump(SOUND_MIX, reinterpret_cast<void*>(&FakeMix));
  std::array<SoundRange, SOUND_RANGES.size()> fake_ranges = SOUND_RANGES;
  for (SoundRange& range : fake_ranges) {
    range.hash = 0xcbf29ce484222325;
    for (uint32_t address = range.lo; address < range.hi; ++address) {
      if (address >= range.field && address < range.field + sizeof(uint32_t)) continue;
      range.hash = (range.hash ^ *at(address)) * 0x100000001b3;
    }
  }
  {
    // T10 (that no site's window meets the mix is sound_guard.hpp's static_assert)
    Expect(sound_sites.size() == 5 && SOUND_RANGES.size() == 6 && SOUND_RANGES[0].lo == SOUND_MIX
               && SOUND_RANGES[0].hi == SOUND_MIX_END && SOUND_RANGES[0].field == SOUND_MIX_END,
           "T10: five sites, six ranges, the mix first and whole");
    bool ranges_fit = true;
    // What another guard's write at a caller range's start must exceed to reach the site's window (CheckSite's).
    constexpr std::array<uint32_t, 5> WINDOW_DISTANCES = {18, 37, 43, 72, 45};
    for (size_t index = 0; index < sound_sites.size(); ++index) {
      const SoundRange& range = SOUND_RANGES[index + 1];
      ranges_fit = ranges_fit && range.field == sound_sites[index].address && range.hi == range.field + sizeof(uint32_t)
                   && range.field - SITE_MARGIN - range.lo == WINDOW_DISTANCES[index];
    }
    Expect(ranges_fit, "T10: each caller range ends with its site, and starts 18 / 37 / 43 / 72 / 45 bytes before the "
                       "site's window");
    clear_log();
    const size_t used_before = near_code_used;
    Expect(sound_guard::DifferingRanges(fake_ranges) == 0
               && sound_guard::CheckGameCode(api, fake_ranges, sound_guard::NULL_PARTITION_END, 0) && log_lines.empty(),
           "T10: the six ranges with the image's own hashes pass, with no line");
    bool each_range_stands_aside = true;
    bool each_control_passes = true;
    for (size_t index = 0; index < fake_ranges.size(); ++index) {
      const SoundRange& range = fake_ranges[index];
      // The range's first byte, its last one outside our field, and (a caller range) the byte 17 before the field,
      // the last one no window holds.
      for (const uint32_t address : {range.lo, range.field - 1, range.field - SITE_MARGIN - 1}) {
        clear_log();
        *at(address) ^= 1;
        char line[192];
        std::snprintf(line, sizeof(line),
                      "renodx_attila64: sound guard: game code at %#x is not the game's (another guard; ranges %#x): "
                      "ours left out, sites checked only",
                      range.lo, 1u << index);
        each_range_stands_aside = each_range_stands_aside
                                  && !sound_guard::CheckGameCode(api, fake_ranges, sound_guard::NULL_PARTITION_END, 0)
                                  && log_lines.size() == 1 && log_lines.front() == line;
        *at(address) ^= 1;
      }
      // The byte just before the range, and a byte of our own field: neither is the range's.
      for (const uint32_t address : {range.lo - 1, (range.field == range.hi) ? range.hi : range.field + 1}) {
        *at(address) ^= 1;
        each_control_passes =
            each_control_passes && sound_guard::CheckGameCode(api, fake_ranges, sound_guard::NULL_PARTITION_END, 0);
        *at(address) ^= 1;
      }
    }
    Expect(each_range_stands_aside,
           "T10: a changed byte in any of the six ranges stands aside, the line with that range's address and bit");
    Expect(each_control_passes, "T10 control: a changed byte before a range, behind the mix or in our own field passes");
    clear_log();
    *at(fake_ranges[2].lo) ^= 1;
    *at(fake_ranges[5].lo) ^= 1;
    Expect(sound_guard::DifferingRanges(fake_ranges) == 0b100100
               && !sound_guard::CheckGameCode(api, fake_ranges, sound_guard::NULL_PARTITION_END, 0)
               && lines_with("game code at 0x36fbb08 is not the game's (another guard; ranges 0x24)") == 1,
           "T10: two changed ranges: both bits, the first one's address");
    *at(fake_ranges[2].lo) ^= 1;
    *at(fake_ranges[5].lo) ^= 1;
    Expect(loader_sites.empty() && near_code_used == used_before, "T10: the check writes nothing and takes no code memory");
    bool windows_checked = true;
    for (const Site& site : sound_sites) {
      windows_checked = windows_checked && CheckSite(site, FOREIGN).refusal == REFUSAL_NONE;
      *at(site.address) ^= 1;
      windows_checked = windows_checked && CheckSite(site, FOREIGN).refusal == REFUSAL_DIFFERS;
      *at(site.address) ^= 1;
      *at(site.address - SITE_MARGIN) ^= 1;
      windows_checked = windows_checked && CheckSite(site, FOREIGN).refusal == REFUSAL_NEIGHBOUR;
      *at(site.address - SITE_MARGIN) ^= 1;
    }
    Expect(windows_checked, "T10: each site's window is the game's; a changed field is DIFFERS, a changed window byte "
                            "NEIGHBOUR");
  }
  {
    // T13
    clear_log();
    Expect(!sound_guard::CheckGameCode(api, fake_ranges, 0x20000, 0)
               && lines_with("renodx_attila64: sound guard: this system's lowest address is 0x20000, not 0x10000: ours "
                             "left out, sites checked only")
                      == 1
               && log_lines.size() == 1 && loader_sites.empty(),
           "T13: a null partition that ends elsewhere stands aside with its own line, nothing written");
    SYSTEM_INFO system = {};
    GetSystemInfo(&system);
    Expect(reinterpret_cast<uintptr_t>(system.lpMinimumApplicationAddress) == sound_guard::NULL_PARTITION_END,
           "T13: this system's lowest address is the relay's bound");
  }

  // T9 and T11: the step. Its refusals first (each leaves the five fields the game's), then the install.
  std::array<AppliedSite, SITES.size()> applied = {};
  const auto fields_are_the_games = [&] {
    return std::ranges::all_of(sound_sites, [&](const Site& site) {
      return std::memcmp(at(site.address), site.window.data() + SITE_MARGIN, site.length) == 0;
    });
  };
  {
    clear_log();
    LoaderApi far_api = api;
    far_api.code_near_game = &FarCode;
    uintptr_t far_relay = 0;
    Expect(sound_guard::Install(far_api, first_skip_address, applied, &far_relay) == REFUSAL_NO_MEMORY
               && far_relay == 0x200000000 && loader_sites.empty() && fields_are_the_games()
               && lines_with(": skipped (NO_MEMORY)") == 5 && *at(far_relay) == 0,
           "T9: a relay out of a rel32's reach of the mix and the sites refuses the row before any write");
    clear_log();
    LoaderApi site_far_api = api;
    site_far_api.code_near_game = &SiteFarCode;
    uintptr_t site_far_relay = 0;
    const Refusal site_far = sound_guard::Install(site_far_api, first_skip_address, applied, &site_far_relay);
    Expect(site_far_relay == SITE_FAR_RELAY
               && trampoline::InJumpReach(SITE_FAR_RELAY + sound_guard::RELAY_JUMP, SOUND_MIX)
               && !trampoline::InJumpReach(sound_sites[0].address - 1, SITE_FAR_RELAY),
           "T9: the second far relay is in reach of the mix and out of the first site's reach");
    Expect(site_far == REFUSAL_NO_MEMORY && loader_sites.empty() && fields_are_the_games()
               && lines_with(": skipped (NO_MEMORY)") == 5 && *at(SITE_FAR_RELAY) == 0,
           "T9: a relay in reach of the mix and out of a site's reach refuses the row before any write");
    clear_log();
    hook_mode = HOOK_NO_MEMORY;
    uintptr_t no_relay = 1;
    Expect(sound_guard::Install(api, first_skip_address, applied, &no_relay) == REFUSAL_NO_MEMORY && no_relay == 0
               && loader_sites.empty() && fields_are_the_games() && lines_with(": skipped (NO_MEMORY)") == 5,
           "T9: no code memory refuses the row before any write");
    hook_mode = HOOK_NORMAL;
    clear_log();
    failing_patch_calls = 0b100;
    uintptr_t refused_relay = 0;
    const Refusal refusal = sound_guard::Install(api, first_skip_address, applied, &refused_relay);
    Expect(refusal == REFUSAL_WRITE_FAILED && loader_sites.size() == 3 && applied[sound_sites[0].label].applied
               && applied[sound_sites[1].label].applied && !applied[sound_sites[2].label].applied
               && lines_with(": applied") == 2 && lines_with("SOUND_CALL_3 0x37261ab: skipped (WRITE_FAILED)") == 1
               && lines_with(": skipped (ROW)") == 2,
           "T9: a write the loader refuses at the third site ends the row: two sites in, the later ones not tried");
    Expect(RevertPatch(api, sound_sites[1], &applied[sound_sites[1].label])
               && RevertPatch(api, sound_sites[0], &applied[sound_sites[0].label]) && fields_are_the_games(),
           "T9: the two written sites come out again as the withdraw loop takes them");
  }
  {
    clear_log();
    const size_t used_before = near_code_used;
    uintptr_t placed = 0;
    const Refusal refusal = sound_guard::Install(api, first_skip_address, applied, &placed);
    const auto expected_relay = sound_guard::FillRelay(placed, SOUND_MIX, first_skip_address);
    int32_t relay_jump = 0;
    std::memcpy(&relay_jump, at(placed + sound_guard::RELAY_JUMP + 1), sizeof(relay_jump));
    Expect(refusal == REFUSAL_NONE && near_code_used - used_before == sound_guard::RELAY.size()
               && std::memcmp(at(placed), expected_relay.data(), expected_relay.size()) == 0
               && placed + sound_guard::RELAY_JUMP + 5 + relay_jump == SOUND_MIX,
           "T9: the step takes exactly the relay's 37 bytes, filled for where it lies, its jmp to the mix");
    bool fields_decode = loader_sites.size() == sound_sites.size() && lines_with(": applied") == 5;
    for (size_t index = 0; index < sound_sites.size() && fields_decode; ++index) {
      const Site& site = sound_sites[index];
      int32_t rel32 = 0;
      std::memcpy(&rel32, at(site.address), sizeof(rel32));
      fields_decode = loader_sites[index] == site.address && uintptr_t{site.address} + site.length + rel32 == placed
                      && applied[site.label].applied && SiteUnchanged(site, applied[site.label]);
    }
    Expect(fields_decode, "T9: each site's rel32, counted from the instruction's end, decodes to the relay");
    // T11: each patched site run. A call site's instruction, then (written here, behind the field) mov eax, <its
    // number>; ret; the tail site is the game's jmp alone, so its mix returns to this test.
    bool calls_run = true;
    for (size_t index = 1; index < sound_sites.size(); ++index) {
      const Site& site = sound_sites[index];
      const uint32_t number = static_cast<uint32_t>(index) + 1;
      uint8_t* behind = at(site.address + site.length);
      behind[0] = 0xb8;
      std::memcpy(behind + 1, &number, sizeof(number));
      behind[5] = 0xc3;
      FlushInstructionCache(GetCurrentProcess(), behind, 6);
      const auto run_site = reinterpret_cast<SiteFn>(uintptr_t{site.address} - 1);
      mix_call = {};
      first_skip = 0;
      const uint32_t forwarded = run_site(valid_source, valid_destination, FloatOf(NEGATIVE_ZERO), FloatOf(QUIET_NAN), FRAMES);
      calls_run = calls_run && forwarded == number && mix_call.calls == 1 && mix_call.source == valid_source
                  && mix_call.destination == valid_destination && mix_call.start_bits == NEGATIVE_ZERO
                  && mix_call.step_bits == QUIET_NAN && mix_call.frames == FRAMES
                  && mix_call.return_address == uintptr_t{site.address} + site.length && first_skip == 0;
      mix_call = {};
      const uint32_t skipped = run_site(0, valid_destination, FloatOf(NEGATIVE_ZERO), FloatOf(QUIET_NAN), FRAMES);
      calls_run = calls_run && skipped == number && mix_call.calls == 0 && first_skip == 1;
    }
    Expect(calls_run, "T11: each patched call site reaches the mix with its own return address, and a null source "
                      "comes back to that site");
    const auto run_tail = reinterpret_cast<MixFn>(uintptr_t{sound_sites[0].address} - 1);
    const Outcome tail_forwarded = run(run_tail, valid_source, valid_destination, NEGATIVE_ZERO, QUIET_NAN);
    const bool tail_returned_here = mix_call.return_address < GAME_LO || mix_call.return_address >= GAME_RESERVE_END;
    const Outcome tail_skipped = run(run_tail, valid_source, 0, NEGATIVE_ZERO, QUIET_NAN);
    Expect(tail_forwarded.forwarded && tail_forwarded.arguments_kept && !tail_forwarded.skipped_flag && tail_returned_here
               && mix_call.calls == 0 && tail_skipped.skipped_flag,
           "T11: the patched tail jump reaches the mix with its caller's return address, and a null destination "
           "returns to that caller");
  }

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
