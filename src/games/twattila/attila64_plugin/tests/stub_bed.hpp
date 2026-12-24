/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// What the tests of the stubs in the game's code share: a site's bytes, a stub in code memory near the game, and a run of
// game code from any address with every register given and read back. One test file includes it.

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>

#include "../game_code.hpp"
#include "../patcher.hpp"
#include "fake_loader.hpp"

// What the naked functions below read and write: outside the namespace, so that the compiler keeps them.
extern "C" {
uint64_t stub_bed_rsp = 0;
uint64_t stub_bed_rax = 0;
uint64_t stub_bed_flags = 0;
uint64_t stub_bed_target = 0;
void* stub_bed_out = nullptr;
}

namespace twattila::attila64_plugin::test {

inline constexpr size_t PAGE = 0x1000;

static uint8_t* At(uintptr_t address) { return reinterpret_cast<uint8_t*>(address); }
template <typename T>
void Put(void* base, size_t offset, T value) {
  std::memcpy(static_cast<uint8_t*>(base) + offset, &value, sizeof(value));
}

// `bytes` bytes that end where memory ends.
static uint8_t* EndsAtPage(size_t bytes) {
  const size_t pages = (bytes + PAGE - 1) & ~(PAGE - 1);
  auto* memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, pages + PAGE, MEM_RESERVE, PAGE_NOACCESS));
  VirtualAlloc(memory, pages, MEM_COMMIT, PAGE_READWRITE);
  return memory + pages - bytes;
}

// A site's bytes for one run: the game's, or a jump to `stub`.
using SiteBytes = std::array<uint8_t, SITE_MAX_LENGTH>;
static SiteBytes GameBytes(const Site& site) {
  SiteBytes bytes = {};
  std::memcpy(bytes.data(), site.window.data() + SITE_MARGIN, site.length);
  return bytes;
}
static SiteBytes JumpTo(const Site& site, const uint8_t* stub) {
  SiteBytes bytes = {};
  bytes.fill(0xcc);
  bytes[0] = 0xe9;
  Put(bytes.data(), 1, static_cast<int32_t>(reinterpret_cast<intptr_t>(stub) - static_cast<intptr_t>(site.address + 5)));
  return bytes;
}
static void Write(uintptr_t address, const uint8_t* bytes, size_t length) {
  std::memcpy(At(address), bytes, length);
  FlushInstructionCache(GetCurrentProcess(), At(address), length);
}
static void SetSite(const Site& site, const SiteBytes& bytes) { Write(site.address, bytes.data(), site.length); }

// A stub of game_code.hpp in code memory near the game, its jump linked as main.cpp links it.
static uint8_t* Place(std::span<const uint8_t> code, std::span<const game_code::StubExit> exits) {
  auto* memory = static_cast<uint8_t*>(FakeCodeNearGame(code.size() + 64));
  std::ranges::copy(code, memory);
  for (const game_code::StubExit& stub_exit : exits) {
    const auto next = reinterpret_cast<intptr_t>(memory + stub_exit.rel32_offset + 4);
    Put(memory, stub_exit.rel32_offset, static_cast<int32_t>(static_cast<intptr_t>(stub_exit.target) - next));
  }
  FlushInstructionCache(GetCurrentProcess(), memory, code.size());
  return memory;
}

struct alignas(32) Machine {
  std::array<uint64_t, 16> gpr = {};  // rax rcx rdx rbx rsp rbp rsi rdi r8..r15
  std::array<std::array<uint8_t, 32>, 16> ymm = {};
  uint64_t flags = 0;  // out alone
};
static_assert(offsetof(Machine, ymm) == 0x80 && offsetof(Machine, flags) == 0x280);
// Jumps to `target` with `in`'s registers; the code there ends at a jump to RunCodeEnd, which writes `out`.
__attribute__((naked)) void RunCode(const Machine* /*in*/, uintptr_t /*target*/, Machine* /*out*/) {
  __asm__(
      ".intel_syntax noprefix\n"
      "push rbx\n push rbp\n push rdi\n push rsi\n push r12\n push r13\n push r14\n push r15\n sub rsp, 168\n"
      "movups [rsp], xmm6\n movups [rsp + 0x10], xmm7\n movups [rsp + 0x20], xmm8\n movups [rsp + 0x30], xmm9\n"
      "movups [rsp + 0x40], xmm10\n movups [rsp + 0x50], xmm11\n movups [rsp + 0x60], xmm12\n movups [rsp + 0x70], xmm13\n"
      "movups [rsp + 0x80], xmm14\n movups [rsp + 0x90], xmm15\n"
      "mov qword ptr [rip + stub_bed_rsp], rsp\n mov qword ptr [rip + stub_bed_target], rdx\n"
      "mov qword ptr [rip + stub_bed_out], r8\n mov rax, rcx\n"
      "vmovups ymm0, [rax + 0x80]\n vmovups ymm1, [rax + 0xa0]\n vmovups ymm2, [rax + 0xc0]\n vmovups ymm3, [rax + 0xe0]\n"
      "vmovups ymm4, [rax + 0x100]\n vmovups ymm5, [rax + 0x120]\n vmovups ymm6, [rax + 0x140]\n vmovups ymm7, [rax + 0x160]\n"
      "vmovups ymm8, [rax + 0x180]\n vmovups ymm9, [rax + 0x1a0]\n vmovups ymm10, [rax + 0x1c0]\n vmovups ymm11, [rax + 0x1e0]\n"
      "vmovups ymm12, [rax + 0x200]\n vmovups ymm13, [rax + 0x220]\n vmovups ymm14, [rax + 0x240]\n vmovups ymm15, [rax + 0x260]\n"
      "mov rcx, [rax + 0x08]\n mov rdx, [rax + 0x10]\n mov rbx, [rax + 0x18]\n mov rsp, [rax + 0x20]\n mov rbp, [rax + 0x28]\n"
      "mov rsi, [rax + 0x30]\n mov rdi, [rax + 0x38]\n mov r8, [rax + 0x40]\n mov r9, [rax + 0x48]\n mov r10, [rax + 0x50]\n"
      "mov r11, [rax + 0x58]\n mov r12, [rax + 0x60]\n mov r13, [rax + 0x68]\n mov r14, [rax + 0x70]\n mov r15, [rax + 0x78]\n"
      "mov rax, [rax]\n jmp qword ptr [rip + stub_bed_target]\n"
      ".att_syntax\n");
}
__attribute__((naked)) void RunCodeEnd() {
  __asm__(
      ".intel_syntax noprefix\n"
      "mov qword ptr [rip + stub_bed_rax], rax\n pushfq\n pop rax\n mov qword ptr [rip + stub_bed_flags], rax\n"
      "mov rax, qword ptr [rip + stub_bed_out]\n"
      "mov [rax + 0x08], rcx\n mov [rax + 0x10], rdx\n mov [rax + 0x18], rbx\n mov [rax + 0x20], rsp\n mov [rax + 0x28], rbp\n"
      "mov [rax + 0x30], rsi\n mov [rax + 0x38], rdi\n mov [rax + 0x40], r8\n mov [rax + 0x48], r9\n mov [rax + 0x50], r10\n"
      "mov [rax + 0x58], r11\n mov [rax + 0x60], r12\n mov [rax + 0x68], r13\n mov [rax + 0x70], r14\n mov [rax + 0x78], r15\n"
      "mov rcx, qword ptr [rip + stub_bed_rax]\n mov [rax], rcx\n mov rcx, qword ptr [rip + stub_bed_flags]\n mov [rax + 0x280], rcx\n"
      "vmovups [rax + 0x80], ymm0\n vmovups [rax + 0xa0], ymm1\n vmovups [rax + 0xc0], ymm2\n vmovups [rax + 0xe0], ymm3\n"
      "vmovups [rax + 0x100], ymm4\n vmovups [rax + 0x120], ymm5\n vmovups [rax + 0x140], ymm6\n vmovups [rax + 0x160], ymm7\n"
      "vmovups [rax + 0x180], ymm8\n vmovups [rax + 0x1a0], ymm9\n vmovups [rax + 0x1c0], ymm10\n vmovups [rax + 0x1e0], ymm11\n"
      "vmovups [rax + 0x200], ymm12\n vmovups [rax + 0x220], ymm13\n vmovups [rax + 0x240], ymm14\n vmovups [rax + 0x260], ymm15\n"
      "vzeroupper\n mov rsp, qword ptr [rip + stub_bed_rsp]\n"
      "movups xmm6, [rsp]\n movups xmm7, [rsp + 0x10]\n movups xmm8, [rsp + 0x20]\n movups xmm9, [rsp + 0x30]\n"
      "movups xmm10, [rsp + 0x40]\n movups xmm11, [rsp + 0x50]\n movups xmm12, [rsp + 0x60]\n movups xmm13, [rsp + 0x70]\n"
      "movups xmm14, [rsp + 0x80]\n movups xmm15, [rsp + 0x90]\n"
      "add rsp, 168\n pop r15\n pop r14\n pop r13\n pop r12\n pop rsi\n pop rdi\n pop rbp\n pop rbx\n ret\n"
      ".att_syntax\n");
}

static bool LineWith(std::string_view text) {
  return std::ranges::any_of(log_lines, [text](const std::string& line) { return line.find(text) != std::string::npos; });
}

// The bytes that stand on a site now.
static SiteBytes Standing(const Site& site) {
  SiteBytes bytes = {};
  std::memcpy(bytes.data(), At(site.address), site.length);
  return bytes;
}

}  // namespace twattila::attila64_plugin::test
