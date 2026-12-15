/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The PerfFix blocks step (main.cpp, game_code.hpp's encoders, perffix_module.hpp) against the game's own blocks.
// perffix_blocks_test.exe <renodx_attila64.dll> <game ELF> [-full]; SKIPPED (exit 77) without the game file.
// - The encoders: every row of sites.h PFX_BLOCKS splits into exactly its form's instructions on its record's slots
//   and the pad rule; the game's mode store and fld in the game file are what the record says; byte arrays taken once
//   from clang-assembled copies of the forms; the contact masks' fourth values are the encoder's bytes.
// - The forms run: a row's form in a frame of its own against the game's own block for that row, under a table of
//   x87 and MXCSR states, every register, the wide registers, the FP state and the frame compared. A cell of the
//   table that must differ and does not proves nothing: INVALID, a failure. -full adds every float32 input per form
//   class at the default state (minutes on every core).
// - The step through the DLL's own init, one copy of the DLL per case: planted blocks (random bytes stand for
//   PerfFix's; none of his are here), a stand-in module named perffix64.dll, the keys, Windows' answer for the
//   register state swapped in the copy's import table, the census arm, the game's start.
// Without AVX-512 on the test PC the rounding form's runs are skipped and the last line says so: not passed.

#include <windows.h>

#include <immintrin.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../cpu_isa.hpp"
#include "../game_code.hpp"
#include "../hooks.hpp"
#include "../perffix_module.hpp"
#include "../plugin_block.h"
#include "fake_loader.hpp"

namespace {

using namespace twattila::attila64_plugin;
using namespace twattila::attila64_plugin::test;
using game_code::PfxCode;

int invalid_count = 0;

uint8_t* At(uintptr_t address) { return reinterpret_cast<uint8_t*>(address); }

// ---- the encoders' bytes, read back --------------------------------------------------------------------------------

enum InsnKind : uint8_t {
  INSN_BAD,
  INSN_VMOVSS_LOAD,
  INSN_VCVTSS2SI_DOWN,
  INSN_VCVTSS2SI_UP,
  INSN_MOV_STORE32,
  INSN_CVTTSS2SI,
  INSN_FNSTCW,
  INSN_MOV_LOAD16,
  INSN_OR16,
  INSN_MOV_STORE16,
  INSN_NOP,
  INSN_JMP_SHORT,
  INSN_INT3,
};

struct Insn {
  InsnKind kind = INSN_BAD;
  size_t size = 0;
  int32_t slot = 0;  // the rsp displacement, or a jmp's distance
};

// The test's own table of the instructions a form may hold, with their lengths: [rsp + slot] as ModRM + SIB + one
// displacement byte (x scale) or four, and the four-byte form only where the one-byte form cannot hold the slot.
Insn DecodeInsn(const uint8_t* bytes, size_t left) {
  const auto with_slot = [&](InsnKind kind, size_t opcode_bytes, uint8_t reg, int32_t scale) -> Insn {
    const uint8_t* operand = bytes + opcode_bytes;
    if (left >= opcode_bytes + 3 && operand[0] == (0x44 | (reg << 3)) && operand[1] == 0x24) {
      return {.kind = kind, .size = opcode_bytes + 3, .slot = static_cast<int8_t>(operand[2]) * scale};
    }
    if (left >= opcode_bytes + 6 && operand[0] == (0x84 | (reg << 3)) && operand[1] == 0x24) {
      int32_t slot = 0;
      std::memcpy(&slot, operand + 2, sizeof(slot));
      const bool short_form_fits = slot % scale == 0 && slot / scale >= -128 && slot / scale <= 127;
      return {.kind = (short_form_fits ? INSN_BAD : kind), .size = opcode_bytes + 6, .slot = slot};
    }
    return {};
  };
  const auto starts_with = [&](std::initializer_list<uint8_t> opcode) {
    return left >= opcode.size() && std::equal(opcode.begin(), opcode.end(), bytes);
  };
  for (size_t nop = game_code::PFX_NOPS.size() - 1; nop != 0; --nop) {
    if (left >= nop && std::equal(bytes, bytes + nop, game_code::PFX_NOPS[nop].begin())) {
      return {.kind = INSN_NOP, .size = nop};
    }
  }
  if (starts_with({0x62, 0xe1, 0x7e, 0x08, 0x10})) return with_slot(INSN_VMOVSS_LOAD, 5, 0, 4);
  if (starts_with({0x62, 0xb1, 0x7e, 0x38, 0x2d, 0xc0})) return {.kind = INSN_VCVTSS2SI_DOWN, .size = 6};
  if (starts_with({0x62, 0xb1, 0x7e, 0x58, 0x2d, 0xc0})) return {.kind = INSN_VCVTSS2SI_UP, .size = 6};
  if (starts_with({0xf3, 0x0f, 0x2c})) return with_slot(INSN_CVTTSS2SI, 3, 0, 1);
  if (starts_with({0x66, 0x8b})) return with_slot(INSN_MOV_LOAD16, 2, 0, 1);
  if (starts_with({0x66, 0x0b})) return with_slot(INSN_OR16, 2, 0, 1);
  if (starts_with({0x66, 0x89})) return with_slot(INSN_MOV_STORE16, 2, 0, 1);
  if (starts_with({0x89})) return with_slot(INSN_MOV_STORE32, 1, 0, 1);
  if (starts_with({0xd9})) return with_slot(INSN_FNSTCW, 1, 7, 1);
  if (starts_with({0xeb}) && left >= 2) return {.kind = INSN_JMP_SHORT, .size = 2, .slot = static_cast<int8_t>(bytes[1])};
  if (starts_with({0xcc})) return {.kind = INSN_INT3, .size = 1};
  return {};
}

struct FormRead {
  bool form_right = false;
  bool pad_right = false;
  bool jump_pad = false;
  size_t lead_nop_bytes = 0;
};

// A block's bytes as the encoder gave them: the form's instructions on the record's slots, then the pad by the rule.
FormRead ReadBlock(const PfxBlock& block, const PfxCode& code) {
  struct Expected {
    InsnKind kind;
    int32_t slot;
  };
  std::vector<Expected> expected;
  switch (block.form) {
    case PFX_FORM_A1_FLOOR:
    case PFX_FORM_A1_CEIL:
      expected = {{INSN_VMOVSS_LOAD, block.source_offset},
                  {((block.form == PFX_FORM_A1_CEIL) ? INSN_VCVTSS2SI_UP : INSN_VCVTSS2SI_DOWN), 0},
                  {INSN_MOV_STORE32, block.result_offset}};
      break;
    case PFX_FORM_KS:
      expected = {{INSN_FNSTCW, block.control_offset},
                  {INSN_MOV_LOAD16, block.control_offset},
                  {INSN_OR16, block.mode_offset},
                  {INSN_MOV_STORE16, block.temp_offset},
                  {INSN_CVTTSS2SI, block.source_offset},
                  {INSN_MOV_STORE32, block.result_offset}};
      break;
    case PFX_FORM_K:
      expected = {{INSN_CVTTSS2SI, block.source_offset}, {INSN_MOV_STORE32, block.result_offset}};
      break;
    default: return {};
  }
  FormRead read = {.form_right = code.size == block.length};
  size_t at = 0;
  for (const Expected& want : expected) {
    const Insn insn = DecodeInsn(code.bytes.data() + at, code.size - std::min(at, code.size));
    read.form_right = read.form_right && insn.kind == want.kind && insn.slot == want.slot;
    at += std::max<size_t>(insn.size, 1);
  }
  if (!read.form_right) return read;
  const size_t pad = block.length - at;
  std::vector<Insn> pad_insns;
  for (size_t pad_at = at; pad_at < block.length;) {
    const Insn insn = DecodeInsn(code.bytes.data() + pad_at, block.length - pad_at);
    if (insn.kind == INSN_BAD) return read;
    pad_insns.push_back(insn);
    pad_at += insn.size;
  }
  if (pad <= game_code::PFX_PAD_NOPS_LONGEST) {
    // The 9-byte nop first, then one more for the rest.
    read.pad_right = pad_insns.size() <= 2
                     && std::ranges::all_of(pad_insns, [](const Insn& insn) { return insn.kind == INSN_NOP; })
                     && (pad_insns.empty() || pad_insns[0].size == std::min<size_t>(pad, 9));
    return read;
  }
  read.jump_pad = true;
  size_t index = 0;
  if (pad_insns[0].kind == INSN_NOP) {
    read.lead_nop_bytes = pad_insns[0].size;
    index = 1;
  }
  const size_t jump_at = block.fld + at + read.lead_nop_bytes;
  const size_t bare_at = block.fld + at;
  // The lead the rule gives for a jmp at the form's end: one byte when the jmp would cross a 32-byte line, two when
  // it would end on one.
  size_t lead_wanted = 0;
  if (bare_at / 32 != (bare_at + 1) / 32) {
    lead_wanted = 1;
  } else if ((bare_at + 2) % 32 == 0) {
    lead_wanted = 2;
  }
  read.pad_right = index < pad_insns.size() && pad_insns[index].kind == INSN_JMP_SHORT
                   && jump_at + 2 + pad_insns[index].slot == size_t{block.fld} + block.length
                   && jump_at / 32 == (jump_at + 1) / 32 && (jump_at + 2) % 32 != 0
                   && read.lead_nop_bytes == lead_wanted
                   && std::all_of(pad_insns.begin() + index + 1, pad_insns.end(),
                                  [](const Insn& insn) { return insn.kind == INSN_INT3; });
  return read;
}

// ---- a form run in a frame of its own ------------------------------------------------------------------------------

// What RunBlock's two pieces of assembly share; the offsets are in their text.
struct RunContext {
  uint64_t host_rsp = 0;
  uint64_t frame_rsp = 0;
  uint64_t code = 0;
  uint64_t state_mask = 0;
  void (*leave)() = nullptr;
  uint8_t* host_state = nullptr;
  uint8_t* state_in = nullptr;
  uint8_t* state_out = nullptr;
  std::array<uint64_t, 15> registers_in = {};   // rax (not loaded), rbx, rcx, rdx, rsi, rdi, rbp, r8..r15
  std::array<uint64_t, 15> registers_out = {};  // rsp, then as above
  uint64_t flags_out = 0;                       // ah: the flags' low byte, al: OF
};
static_assert(offsetof(RunContext, frame_rsp) == 8 && offsetof(RunContext, code) == 16
              && offsetof(RunContext, state_mask) == 24 && offsetof(RunContext, leave) == 32
              && offsetof(RunContext, host_state) == 40 && offsetof(RunContext, state_in) == 48
              && offsetof(RunContext, state_out) == 56 && offsetof(RunContext, registers_in) == 64
              && offsetof(RunContext, registers_out) == 184 && offsetof(RunContext, flags_out) == 304);

// Into the block: the caller's registers kept, the whole extended state saved and the test's loaded, every general
// register but rax loaded (rax holds the context: every form may change rax), rsp into the frame, and a jump to the
// code. Nothing is pushed or written near the frame's rsp.
extern "C" __attribute__((naked)) void PfxRunEnter(RunContext* /*context*/) {
  __asm__(R"(
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, 0(%rcx)
    movq %rcx, %rbx
    movq 24(%rbx), %rax
    movq %rax, %rdx
    shrq $32, %rdx
    movq 40(%rbx), %rcx
    xsave64 (%rcx)
    movq 48(%rbx), %rcx
    xrstor64 (%rcx)
    movq %rbx, %rax
    movq 72(%rax), %rbx
    movq 80(%rax), %rcx
    movq 88(%rax), %rdx
    movq 96(%rax), %rsi
    movq 104(%rax), %rdi
    movq 112(%rax), %rbp
    movq 120(%rax), %r8
    movq 128(%rax), %r9
    movq 136(%rax), %r10
    movq 144(%rax), %r11
    movq 152(%rax), %r12
    movq 160(%rax), %r13
    movq 168(%rax), %r14
    movq 176(%rax), %r15
    movq 8(%rax), %rsp
    jmpq *16(%rax)
  )");
}

// Out of the block (rax = the context, from the bytes behind the block): every register stored, the extended state
// saved and the caller's put back, and the return to PfxRunEnter's caller.
extern "C" __attribute__((naked)) void PfxRunLeave() {
  __asm__(R"(
    movq %rsp, 184(%rax)
    movq %rbx, 192(%rax)
    movq %rcx, 200(%rax)
    movq %rdx, 208(%rax)
    movq %rsi, 216(%rax)
    movq %rdi, 224(%rax)
    movq %rbp, 232(%rax)
    movq %r8, 240(%rax)
    movq %r9, 248(%rax)
    movq %r10, 256(%rax)
    movq %r11, 264(%rax)
    movq %r12, 272(%rax)
    movq %r13, 280(%rax)
    movq %r14, 288(%rax)
    movq %r15, 296(%rax)
    movq %rax, %rbx
    movq 24(%rbx), %rax
    movq %rax, %rdx
    shrq $32, %rdx
    movq 56(%rbx), %rcx
    xsave64 (%rcx)
    movq 40(%rbx), %rcx
    xrstor64 (%rcx)
    movq 0(%rbx), %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    retq
  )");
}

inline constexpr size_t STATE_BYTES = 4096;
inline constexpr size_t STATE_LEGACY_BYTES = 512;
inline constexpr size_t STATE_HEADER_BYTES = 64;
inline constexpr size_t STATE_MXCSR = 24;
inline constexpr size_t STATE_XMM = 160;
// The extended state's parts behind the header (CPUID leaf 0xd: offset in ebx, size in eax): AVX, opmask, ZMM_Hi256,
// Hi16_ZMM.
struct StatePart {
  uint32_t feature = 0;
  uint32_t offset = 0;
  uint32_t size = 0;
};
uint64_t state_mask = 0;
std::vector<StatePart> state_parts;

struct FpState {
  uint16_t x87_control = 0x27f;
  uint32_t mxcsr = 0x1f80;
};

// One block's test bed: its frame, the two pieces of code (the game's block and ours, each behind the game's mode
// store and in front of the bytes that leave), and the state images.
struct Bed {
  const PfxBlock* block = nullptr;
  RunContext context = {};
  std::vector<uint8_t> frame;
  std::vector<uint8_t> frame_before;
  std::vector<uint8_t> games_frame;
  std::vector<size_t> loose;  // the frame bytes that are not compared
  size_t window = 0;          // the frame's bytes from its start that a run can write: copied and compared per input
  size_t rsp_offset = 0;
  uint8_t* code = nullptr;
  uint8_t* states = nullptr;  // host, in, the game's out, ours out
  std::array<uint64_t, 15> games_registers = {};
  uint64_t games_flags = 0;
};

inline constexpr size_t BED_CODE_OURS = 256;
inline constexpr size_t FRAME_MARGIN = 256;
// A record of a block without the KS form does not name the game's two control-word slots: room for them above rsp,
// until the first run has shown where they are.
inline constexpr size_t FRAME_BYTES_ABOVE = 0x10000;

// `bytes` behind the game's mode store, then: lahf; seto al; mov [flags_out], rax; mov rax, context;
// jmp [rax + 32] (PfxRunLeave).
void WriteBedCode(Bed* bed, size_t offset, const uint8_t* bytes) {
  const PfxBlock& block = *bed->block;
  uint8_t* code = bed->code + offset;
  std::memcpy(code, At(uintptr_t{block.fld} - block.store_back), block.store_back);
  code += block.store_back;
  std::memcpy(code, bytes, block.length);
  code += block.length;
  const std::array<uint8_t, 6> flags = {0x9f, 0x0f, 0x90, 0xc0, 0x48, 0xa3};
  std::memcpy(code, flags.data(), flags.size());
  code += flags.size();
  const uint64_t* flags_out = &bed->context.flags_out;
  std::memcpy(code, &flags_out, sizeof(flags_out));
  code += sizeof(flags_out);
  *code++ = 0x48;
  *code++ = 0xb8;
  const RunContext* context = &bed->context;
  std::memcpy(code, &context, sizeof(context));
  code += sizeof(context);
  *code++ = 0xff;
  *code++ = 0x60;
  *code++ = 0x20;
}

void MakeBed(Bed* bed, const PfxBlock& block, const uint8_t* games_block) {
  bed->block = &block;
  int32_t lowest = 0;
  int32_t highest = 0;
  for (const int32_t slot : {block.source_offset, block.result_offset, int32_t{block.control_offset},
                             int32_t{block.temp_offset}, block.mode_offset}) {
    lowest = std::min(lowest, slot);
    highest = std::max(highest, slot);
  }
  bed->rsp_offset = static_cast<size_t>(-lowest) + FRAME_MARGIN;
  bed->frame.assign(bed->rsp_offset + highest + FRAME_BYTES_ABOVE, 0xee);
  bed->frame_before = bed->frame;
  bed->games_frame = bed->frame;
  bed->window = bed->frame.size();
  bed->code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
  bed->states = static_cast<uint8_t*>(_aligned_malloc(4 * STATE_BYTES, 64));
  std::memset(bed->states, 0, 4 * STATE_BYTES);
  bed->context.frame_rsp = reinterpret_cast<uint64_t>(bed->frame.data() + bed->rsp_offset);
  bed->context.state_mask = state_mask;
  bed->context.leave = &PfxRunLeave;
  bed->context.host_state = bed->states;
  bed->context.state_in = bed->states + STATE_BYTES;
  for (size_t index = 0; index < bed->context.registers_in.size(); ++index) {
    bed->context.registers_in[index] = 0x1111111111111111 * (index + 1);
  }
  WriteBedCode(bed, 0, games_block);
  WriteBedCode(bed, BED_CODE_OURS, game_code::EncodePfxBlock(block).bytes.data());
  FlushInstructionCache(GetCurrentProcess(), bed->code, 4096);
}

void FreeBed(Bed* bed) {
  VirtualFree(bed->code, 0, MEM_RELEASE);
  _aligned_free(bed->states);
}

// The state both blocks start from: this thread's own, with the x87 control word and MXCSR asked for, an empty x87
// stack, no flag set, and a pattern in every vector and mask register.
__attribute__((target("xsave"))) void SetState(Bed* bed, FpState state) {
  uint8_t* image = bed->context.state_in;
  std::memset(image, 0, STATE_BYTES);
  _xsave64(image, state_mask);
  std::memcpy(image, &state.x87_control, sizeof(state.x87_control));
  std::memset(image + 2, 0, 3);  // the status word, the tags: every register empty
  std::memcpy(image + STATE_MXCSR, &state.mxcsr, sizeof(state.mxcsr));
  for (size_t byte = 0; byte < 256; ++byte) {
    image[STATE_XMM + byte] = static_cast<uint8_t>(0x40 + byte);
  }
  std::memset(image + STATE_LEGACY_BYTES, 0, STATE_HEADER_BYTES);
  std::memcpy(image + STATE_LEGACY_BYTES, &state_mask, sizeof(state_mask));
  for (const StatePart& part : state_parts) {
    for (uint32_t byte = 0; byte < part.size; ++byte) {
      image[part.offset + byte] = static_cast<uint8_t>(0x80 + (part.feature * 16) + byte);
    }
  }
}

// One input through the game's block and through ours; whether anything that is compared differs.
// Compared: the result slot and every frame byte but the loose ones; every general register but rax (rsp too); the
// vector and mask registers at full width (zmm16 not for the rounding form, which uses it); the x87 control word,
// stack top and tags; MXCSR without its six flags, which the rounding form must leave alone (no exception is raised
// under {sae}) and a chop form may only add inexact and invalid to; for KS the five flags its `or` defines.
bool Differs(Bed* bed, uint32_t input, FpState state, bool learn_loose) {
  const PfxBlock& block = *bed->block;
  const bool rounding = block.form == PFX_FORM_A1_FLOOR || block.form == PFX_FORM_A1_CEIL;
  uint8_t* rsp = bed->frame.data() + bed->rsp_offset;
  const auto run = [&](size_t code_offset, uint8_t* state_out) {
    std::memcpy(bed->frame.data(), bed->frame_before.data(), bed->window);
    std::memcpy(rsp + block.source_offset, &input, sizeof(input));
    bed->context.code = reinterpret_cast<uint64_t>(bed->code + code_offset);
    bed->context.state_out = state_out;
    PfxRunEnter(&bed->context);
  };
  uint8_t* games_state = bed->states + (2 * STATE_BYTES);
  uint8_t* our_state = bed->states + (3 * STATE_BYTES);
  if (learn_loose) {
    bed->window = bed->frame.size();
  }
  run(0, games_state);
  if (learn_loose) {
    // What the game's block writes besides its result and its mode store's slot: its two control-word slots, which
    // the rounding form and K leave unwritten (the table's rows have proven them dead); KS writes them as the game
    // does. The last byte written gives the window.
    bed->loose.clear();
    size_t last_written = bed->rsp_offset + std::max({block.source_offset, block.result_offset, block.mode_offset, 0});
    for (size_t byte = 0; byte < bed->frame.size(); ++byte) {
      if (bed->frame[byte] == bed->frame_before[byte]) continue;
      last_written = std::max(last_written, byte);
      const ptrdiff_t slot = static_cast<ptrdiff_t>(byte) - static_cast<ptrdiff_t>(bed->rsp_offset);
      const bool compared = (slot >= block.result_offset && slot < block.result_offset + 4)
                            || (slot >= block.source_offset && slot < block.source_offset + 4)
                            || (slot >= block.mode_offset && slot < block.mode_offset + 2);
      if (block.form != PFX_FORM_KS && !compared) {
        bed->loose.push_back(byte);
      }
    }
    bed->window = std::min(bed->frame.size(), last_written + FRAME_MARGIN);
  }
  std::memcpy(bed->games_frame.data(), bed->frame.data(), bed->window);
  bed->games_registers = bed->context.registers_out;
  bed->games_flags = bed->context.flags_out;
  run(BED_CODE_OURS, our_state);
  bool differs = bed->context.registers_out != bed->games_registers
                 || bed->context.registers_out[0] != bed->context.frame_rsp;
  if (block.form == PFX_FORM_KS) {
    differs = differs || ((bed->context.flags_out ^ bed->games_flags) & 0xc501) != 0;
  }
  for (const size_t byte : bed->loose) {
    bed->frame[byte] = bed->games_frame[byte];
  }
  differs = differs || std::memcmp(bed->frame.data(), bed->games_frame.data(), bed->window) != 0;
  // The legacy area: control word; status word's stack top; tags; MXCSR; xmm0-15.
  uint16_t games_status = 0;
  uint16_t our_status = 0;
  std::memcpy(&games_status, games_state + 2, sizeof(games_status));
  std::memcpy(&our_status, our_state + 2, sizeof(our_status));
  uint32_t games_mxcsr = 0;
  uint32_t our_mxcsr = 0;
  std::memcpy(&games_mxcsr, games_state + STATE_MXCSR, sizeof(games_mxcsr));
  std::memcpy(&our_mxcsr, our_state + STATE_MXCSR, sizeof(our_mxcsr));
  const uint32_t new_flags = (our_mxcsr & 0x3f) & ~(state.mxcsr & 0x3f);
  differs = differs || std::memcmp(games_state, our_state, 2) != 0 || ((games_status ^ our_status) & 0x3800) != 0
            || games_state[4] != our_state[4] || ((games_mxcsr ^ our_mxcsr) & 0xffc0) != 0
            || (new_flags & (rounding ? 0x3f : 0x1e)) != 0
            || std::memcmp(games_state + STATE_XMM, our_state + STATE_XMM, 256) != 0;
  for (const StatePart& part : state_parts) {
    const uint32_t skipped = ((rounding && part.feature == XSTATE_AVX512_ZMM) ? 64 : 0);
    differs = differs
              || std::memcmp(games_state + part.offset + skipped, our_state + part.offset + skipped, part.size - skipped)
                     != 0;
  }
  return differs;
}

enum Cell : uint8_t { CELL_SAME, CELL_MUST_DIFFER, CELL_DENORMALS_DIFFER };

struct StateRow {
  const char* name;
  FpState state;
  Cell floor;
  Cell ceil;
};
// The chop forms are the same as the game's block in every state.
inline constexpr std::array<StateRow, 10> STATE_ROWS = {{
    {"x87 0x27f (the game's own)", {0x27f, 0x1f80}, CELL_SAME, CELL_SAME},
    {"x87 0x37f", {0x37f, 0x1f80}, CELL_SAME, CELL_SAME},
    {"MXCSR round down", {0x27f, 0x3f80}, CELL_SAME, CELL_SAME},
    {"MXCSR round up", {0x27f, 0x5f80}, CELL_SAME, CELL_SAME},
    {"MXCSR chop", {0x27f, 0x7f80}, CELL_SAME, CELL_SAME},
    {"MXCSR flush to zero", {0x27f, 0x9f80}, CELL_SAME, CELL_SAME},
    {"x87 round down 0x67f", {0x67f, 0x1f80}, CELL_SAME, CELL_MUST_DIFFER},
    {"x87 round up 0xa7f", {0xa7f, 0x1f80}, CELL_MUST_DIFFER, CELL_SAME},
    {"x87 chop 0xe7f", {0xe7f, 0x1f80}, CELL_MUST_DIFFER, CELL_MUST_DIFFER},
    {"MXCSR denormals are zero 0x1fc0", {0x27f, 0x1fc0}, CELL_DENORMALS_DIFFER, CELL_DENORMALS_DIFFER},
}};

inline constexpr std::array<uint32_t, 40> EDGE_INPUTS = {
    0x00000000, 0x80000000, 0x00000001, 0x80000001, 0x007fffff, 0x807fffff, 0x00800000, 0x80800000,
    0x3effffff, 0x3f000000, 0x3f000001, 0xbf000000, 0x3f7fffff, 0x3f800000, 0xbf800000, 0x3fc00000,
    0xbfc00000, 0x40200000, 0xc0200000, 0x4b000000, 0xcb000000, 0x4b7fffff, 0x4effffff, 0x4f000000,
    0xceffffff, 0xcf000000, 0xcf000001, 0x4f800000, 0x5f000000, 0xdf000000, 0x7f7fffff, 0xff7fffff,
    0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000, 0x7f800001, 0xffa00000, 0x3f400000, 0xbf400000,
};

struct RowResult {
  std::array<uint64_t, STATE_ROWS.size()> differing = {};
  std::array<bool, STATE_ROWS.size()> cell_right = {};
  std::array<uint32_t, STATE_ROWS.size()> first_wrong = {};
  uint64_t every_input_differing = 0;
  uint64_t denormals_differing = 0;
};

Cell CellOf(const PfxBlock& block, const StateRow& row) {
  switch (block.form) {
    case PFX_FORM_A1_FLOOR: return row.floor;
    case PFX_FORM_A1_CEIL:  return row.ceil;
    default:                return CELL_SAME;
  }
}

// One row under every state: the edges and `random_count` inputs (2^20 at the default state, 2^16 at the others);
// with `every_denormal`, every denormal of both signs in the denormals-are-zero state as well.
void RunRow(const PfxBlock& block, const uint8_t* games_block, bool every_denormal, RowResult* result) {
  Bed bed;
  MakeBed(&bed, block, games_block);
  for (size_t state_index = 0; state_index < STATE_ROWS.size(); ++state_index) {
    const StateRow& row = STATE_ROWS[state_index];
    const Cell cell = CellOf(block, row);
    SetState(&bed, row.state);
    Differs(&bed, 0x3fc00000, row.state, true);
    bool right = true;
    const auto one = [&](uint32_t input) {
      const bool differs = Differs(&bed, input, row.state, false);
      result->differing[state_index] += (differs ? 1 : 0);
      bool wanted = differs;
      if (cell == CELL_SAME) {
        wanted = false;
      } else if (cell == CELL_DENORMALS_DIFFER) {
        // The game's x87 load takes a denormal as it is: floor of a negative one is -1, ceil of a positive one 1;
        // ours reads it as zero under this MXCSR bit.
        const bool denormal = (input & 0x7f800000) == 0 && (input & 0x007fffff) != 0;
        wanted = denormal && ((input >> 31) != 0) == (block.form == PFX_FORM_A1_FLOOR);
      }
      if (differs != wanted && right) {
        right = false;
        result->first_wrong[state_index] = input;
      }
      return differs;
    };
    for (const uint32_t input : EDGE_INPUTS) {
      one(input);
    }
    uint64_t seed = 0x9e3779b97f4a7c15 * (block.fld + state_index + 1);
    const size_t random_count = ((state_index == 0) ? (size_t{1} << 20) : (size_t{1} << 16));
    for (size_t index = 0; index < random_count; ++index) {
      seed += 0x9e3779b97f4a7c15;
      uint64_t mixed = (seed ^ (seed >> 30)) * 0xbf58476d1ce4e5b9;
      mixed = (mixed ^ (mixed >> 27)) * 0x94d049bb133111eb;
      one(static_cast<uint32_t>(mixed >> 32));
    }
    if (cell == CELL_DENORMALS_DIFFER && every_denormal) {
      for (uint32_t input = 1; input <= 0x007fffff; ++input) {
        result->denormals_differing += (one(input) ? 1 : 0);
        result->denormals_differing += (one(input | 0x80000000) ? 1 : 0);
      }
    }
    result->cell_right[state_index] = right && (cell != CELL_MUST_DIFFER || result->differing[state_index] != 0);
  }
  FreeBed(&bed);
}

// Every float32 input at the default state, on every core.
uint64_t RunEveryInput(const PfxBlock& block, const uint8_t* games_block) {
  const unsigned thread_count = std::max(1u, std::thread::hardware_concurrency());
  std::atomic<uint64_t> differing = 0;
  std::vector<std::thread> threads;
  for (unsigned thread = 0; thread < thread_count; ++thread) {
    threads.emplace_back([&, thread] {
      Bed bed;
      MakeBed(&bed, block, games_block);
      SetState(&bed, STATE_ROWS[0].state);
      Differs(&bed, 0x3fc00000, STATE_ROWS[0].state, true);
      uint64_t count = 0;
      for (uint64_t input = thread; input < (uint64_t{1} << 32); input += thread_count) {
        count += (Differs(&bed, static_cast<uint32_t>(input), STATE_ROWS[0].state, false) ? 1 : 0);
      }
      differing += count;
      FreeBed(&bed);
    });
  }
  for (std::thread& thread : threads) {
    thread.join();
  }
  return differing;
}

const char* FormWord(PfxForm form) {
  switch (form) {
    case PFX_FORM_A1_FLOOR: return "A1 floor";
    case PFX_FORM_A1_CEIL:  return "A1 ceil";
    case PFX_FORM_K:        return "K";
    case PFX_FORM_KS:       return "K-S";
    default:                return "-";
  }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game range 0x400000..0x527d000 is taken\n");
    return EXIT_SKIPPED;
  }
  if (argc < 3) {
    std::printf("SKIPPED: perffix_blocks_test.exe <renodx_attila64.dll> <game ELF> [-full]\n");
    return EXIT_SKIPPED;
  }
  const bool full = argc > 3 && std::wstring_view(argv[3]) == L"-full";
  GameImage image;
  if (const int mapped = MapGameElf(argv[2], &image); mapped != 0) return mapped;
  const std::vector<uint8_t> mapped(At(GAME_LO), At(image.end));
  const auto games_bytes = [&mapped](uintptr_t address) { return mapped.data() + (address - GAME_LO); };
  const cpu_isa::IsaSupport isa = cpu_isa::SupportedIsa(cpu_isa::ReadCpuFeatures());
  const bool avx512 = isa.avx512f == cpu_isa::ISA_USABLE;

  // T-P1, T-P3: every row of the table. The record against the game file: the mode store, a fld of a float
  // (D9 /0: every form loads 32 bits), the block's hash. The encoder's bytes: the form's instructions on the
  // record's slots, the pad by its rule.
  size_t form_rows = 0;
  size_t jump_pads = 0;
  size_t lead_pads = 0;
  {
    bool records_right = true;
    bool forms_right = true;
    bool pads_right = true;
    for (const PfxBlock& block : PFX_BLOCKS) {
      const uint8_t* fld = games_bytes(block.fld);
      if (!game_code::PfxStoreIsGames(block, fld - block.store_back) || fld[0] != 0xd9 || (fld[1] & 0x38) != 0
          || (fld[1] & 0x07) != 0x04 || fld[2] != 0x24
          || battle_step::Fnv1a<uint64_t>(fld, block.length) != block.game_hash) {
        if (records_right) {
          std::printf("  block %#x: its record is not the game file's\n", block.fld);
        }
        records_right = false;
      }
      if (block.form == PFX_FORM_NONE) {
        forms_right = forms_right && game_code::EncodePfxBlock(block).size == 0;
        continue;
      }
      ++form_rows;
      const FormRead read = ReadBlock(block, game_code::EncodePfxBlock(block));
      if ((!read.form_right && forms_right) || (read.form_right && !read.pad_right && pads_right)) {
        std::printf("  block %#x (%s): its %s is not the rule's\n", block.fld, FormWord(block.form),
                    (read.form_right ? "pad" : "form"));
      }
      forms_right = forms_right && read.form_right;
      pads_right = pads_right && read.pad_right;
      jump_pads += (read.jump_pad ? 1 : 0);
      lead_pads += ((read.lead_nop_bytes != 0) ? 1 : 0);
    }
    std::printf("T-P1: %zu rows, %zu with a form, %zu on the jmp pad, %zu of them with a nop in front of the jmp\n",
                PFX_BLOCKS.size(), form_rows, jump_pads, lead_pads);
    Expect(records_right, "T-P1: every row's mode store, 32-bit fld and block hash are the game file's");
    Expect(forms_right, "T-P1: every row's bytes are its form's instructions on its record's slots, the block's length");
    Expect(pads_right, "T-P3: every row's pad is nops up to 18 bytes, else a jmp short to the block's end clear of "
                       "the 32-byte lines with int3 behind it");
    // Pinned from the generator's own count (846 rows on the jmp pad, 68 with nops in front).
    Expect(jump_pads == 846 && lead_pads == 68, "T-P3: 846 rows are on the jmp pad, 68 of them with a nop in front");
  }
  // T-P3's own rows: an 18-byte pad is nops and a 19-byte one a jmp; a jmp that would cross a 32-byte line gets one
  // nop byte in front, one that would end on a line two.
  {
    const auto pad_of = [](uint32_t fld, uint8_t length) {
      const PfxBlock block = {.fld = fld, .source_offset = 48, .result_offset = 36, .length = length,
                              .form = PFX_FORM_K};
      return ReadBlock(block, game_code::EncodePfxBlock(block));
    };
    const FormRead nops = pad_of(0x1000, 28);
    const FormRead jump = pad_of(0x1000, 29);
    const FormRead crossing = pad_of(0x1000 + 21, 40);  // K is 10 bytes: the jmp would start on the line's last byte
    const FormRead ending = pad_of(0x1000 + 20, 40);    // the jmp would end on the line
    Expect(nops.form_right && nops.pad_right && !nops.jump_pad, "T-P3: an 18-byte pad is nops");
    Expect(jump.form_right && jump.pad_right && jump.jump_pad && jump.lead_nop_bytes == 0, "T-P3: a 19-byte pad is a jmp");
    Expect(crossing.pad_right && crossing.lead_nop_bytes == 1 && ending.pad_right && ending.lead_nop_bytes == 2,
           "T-P3: a jmp that would cross a 32-byte line has one nop byte in front, one that would end on it two");
  }
  // T-P1b: the forms against bytes clang assembled from their text (taken once, from the bench's copies of the forms).
  {
    constexpr std::array<uint8_t, 18> A1_FLOOR = {0x62, 0xe1, 0x7e, 0x08, 0x10, 0x44, 0x24, 0x0c, 0x62,
                                                  0xb1, 0x7e, 0x38, 0x2d, 0xc0, 0x89, 0x44, 0x24, 0x24};
    constexpr std::array<uint8_t, 18> A1_CEIL = {0x62, 0xe1, 0x7e, 0x08, 0x10, 0x44, 0x24, 0x0c, 0x62,
                                                 0xb1, 0x7e, 0x58, 0x2d, 0xc0, 0x89, 0x44, 0x24, 0x24};
    constexpr std::array<uint8_t, 10> K = {0xf3, 0x0f, 0x2c, 0x44, 0x24, 0xfc, 0x89, 0x44, 0x24, 0xf0};
    constexpr std::array<uint8_t, 29> KS = {0xd9, 0x7c, 0x24, 0xf8, 0x66, 0x8b, 0x44, 0x24, 0xf8, 0x66,
                                            0x0b, 0x44, 0x24, 0xfa, 0x66, 0x89, 0x44, 0x24, 0xf6, 0xf3,
                                            0x0f, 0x2c, 0x44, 0x24, 0xfc, 0x89, 0x44, 0x24, 0xf0};
    const auto same = [](const PfxCode& code, std::span<const uint8_t> bytes) {
      return code.size == bytes.size() && std::equal(bytes.begin(), bytes.end(), code.bytes.begin());
    };
    Expect(same(game_code::EncodeA1(0x30, 0x24, false), A1_FLOOR), "T-P1b: A1 floor's bytes are the assembler's");
    Expect(same(game_code::EncodeA1(0x30, 0x24, true), A1_CEIL), "T-P1b: A1 ceil's bytes are the assembler's");
    Expect(same(game_code::EncodeK(-4, -16), K), "T-P1b: K's bytes are the assembler's");
    Expect(same(game_code::EncodeKs(-8, -6, -10, -4, -16), KS), "T-P1b: K-S's bytes are the assembler's");
    // As placed in the bench: A1 in a 60-byte block (a jmp over 40 bytes), K-S in a 36-byte block (a 7-byte nop).
    const PfxCode placed_a1 = game_code::EncodePfxBlock(
        {.fld = 0x1000, .source_offset = 0x30, .result_offset = 0x24, .length = 60, .form = PFX_FORM_A1_FLOOR});
    const PfxCode placed_ks = game_code::EncodePfxBlock({.fld = 0x1000, .source_offset = -4, .result_offset = -16,
                                                         .control_offset = -8, .temp_offset = -10, .mode_offset = -6,
                                                         .length = 36, .form = PFX_FORM_KS});
    constexpr std::array<uint8_t, 7> NOP7 = {0x0f, 0x1f, 0x80, 0x00, 0x00, 0x00, 0x00};
    Expect(placed_a1.size == 60 && placed_a1.bytes[18] == 0xeb && placed_a1.bytes[19] == 0x28
               && std::all_of(placed_a1.bytes.begin() + 20, placed_a1.bytes.begin() + 60,
                              [](uint8_t byte) { return byte == 0xcc; })
               && placed_ks.size == 36 && std::equal(NOP7.begin(), NOP7.end(), placed_ks.bytes.begin() + 29),
           "T-P1b: A1 in a 60-byte block and K-S in a 36-byte block are the assembler's with their pads");
  }
  // T-P5: the contact masks over PerfFix 7.7.1's blocks hold our rewrite as their fourth value: the hash of the
  // encoder's bytes for that block. The one window of those functions that is not his has three values, none ours.
  {
    size_t fourth_values = 0;
    bool fourth_right = true;
    bool three_right = true;
    size_t value_index = 0;
    for (const battle_step::ContactMask& mask : battle_step::CONTACT_MASKS) {
      const std::span values(battle_step::CONTACT_MASK_VALUES.data() + value_index, mask.value_count);
      value_index += mask.value_count;
      const auto block = std::ranges::find(PFX_BLOCKS, mask.start, &PfxBlock::fld);
      if (mask.value_count < 3) continue;
      // 0 where the table has no form for the window's block: no value of a mask.
      const uint64_t ours =
          ((block != PFX_BLOCKS.end() && block->length == mask.size && block->form != PFX_FORM_NONE)
               ? battle_step::Fnv1a<uint64_t>(game_code::EncodePfxBlock(*block).bytes.data(), block->length)
               : 0);
      if (mask.value_count == 4) {
        ++fourth_values;
        if (values[3] != ours) {
          std::printf("  contact mask %#x: its fourth value is not the encoder's %016llx\n", mask.start, ours);
          fourth_right = false;
        }
      } else {
        three_right = three_right && mask.start == 0x796d4b && std::ranges::find(values, ours) == values.end()
                      && values[2] == values[0];
      }
    }
    Expect(fourth_right && fourth_values == 17, "T-P5: the 17 contact masks' fourth values are the encoder's bytes' hashes");
    Expect(three_right, "T-P5: the window PerfFix 7.7.1 leaves (0x796d4b) has three values and none is our rewrite");
  }
  // I-P7's rule: how the add-on's two rows show, by the instruction set's state and PerfFix's.
  {
    using cpu_isa::IsaRowFor;
    using perffix_module::PerfFixRowFor;
    constexpr std::string_view NEEDS = "Needs PerfFix 7.7.1.";
    constexpr std::string_view WINDOWS = "Windows has this turned off.";
    for (const perffix_module::ModuleState state :
         {perffix_module::PERFFIX_NOT_LOADED, perffix_module::PERFFIX_OTHER_VERSION, perffix_module::PERFFIX_771}) {
      const bool is_771 = state == perffix_module::PERFFIX_771;
      const cpu_isa::IsaRow no_bit = PerfFixRowFor(IsaRowFor(cpu_isa::ISA_NO_CPU_BIT), state);
      const cpu_isa::IsaRow no_state = PerfFixRowFor(IsaRowFor(cpu_isa::ISA_NO_SYSTEM_STATE), state);
      const cpu_isa::IsaRow usable = PerfFixRowFor(IsaRowFor(cpu_isa::ISA_USABLE), state);
      Expect(!no_bit.shown && !no_bit.enabled, "I-P7: a row whose instruction set the CPU lacks stays hidden");
      Expect(no_state.shown && !no_state.enabled && no_state.greyed_tooltip != nullptr
                 && no_state.greyed_tooltip == WINDOWS,
             "I-P7: with the register state off the row is greyed with Windows' text, with PerfFix or without");
      Expect(usable.shown && usable.enabled == is_771
                 && (is_771 ? usable.greyed_tooltip == nullptr
                            : (usable.greyed_tooltip != nullptr && usable.greyed_tooltip == NEEDS)),
             "I-P7: a usable row is enabled only with PerfFix 7.7.1, else greyed with its text");
    }
    // What the three stand-ins for Windows' answer give the rule (the DLL's cases below swap the same answers in).
    const cpu_isa::CpuFeatures cpu = {.max_leaf = 7, .leaf7_ebx = cpu_isa::LEAF7_EBX_AVX512F};
    const auto state_with = [&cpu](uint64_t enabled_state, uint32_t leaf7_ebx) {
      return cpu_isa::SupportedIsa({.max_leaf = cpu.max_leaf, .leaf7_ebx = leaf7_ebx, .enabled_state = enabled_state})
          .avx512f;
    };
    Expect(state_with(0x7, cpu.leaf7_ebx) == cpu_isa::ISA_NO_SYSTEM_STATE
               && state_with(0x67, cpu.leaf7_ebx) == cpu_isa::ISA_NO_SYSTEM_STATE
               && state_with(0xe7, cpu.leaf7_ebx) == cpu_isa::ISA_USABLE
               && state_with(0xe7, 0) == cpu_isa::ISA_NO_CPU_BIT,
           "I-P7: Windows' answers 0x7 and 0x67 are no state, 0xe7 usable, no CPU bit hidden");
  }

  // T-P2: the forms run against the game's own blocks. One row per form and displacement shape of its two slots, one
  // with slots below rsp and one with a slot at rsp itself, where the table has them.
  struct RunRowJob {
    const PfxBlock* block;
    const char* shape;
    bool every_denormal;
    RowResult result;
  };
  std::vector<RunRowJob> jobs;
  {
    state_mask = GetEnabledXStateFeatures() & (XSTATE_MASK_LEGACY | XSTATE_MASK_AVX | XSTATE_MASK_AVX512);
    for (const uint32_t feature : {XSTATE_AVX, XSTATE_AVX512_KMASK, XSTATE_AVX512_ZMM_H, XSTATE_AVX512_ZMM}) {
      if ((state_mask & (uint64_t{1} << feature)) == 0) continue;
      int leaf[4] = {};
      __cpuidex(leaf, 0xd, static_cast<int>(feature));
      state_parts.push_back({.feature = feature, .offset = static_cast<uint32_t>(leaf[1]),
                             .size = static_cast<uint32_t>(leaf[0])});
      if (static_cast<size_t>(leaf[1]) + leaf[0] > STATE_BYTES) {
        std::printf("FAIL: the extended state is larger than the test's buffer\n");
        return 1;
      }
    }
    struct Shape {
      const char* name;
      bool (*fits)(const PfxBlock&, bool source_short, bool result_short);
    };
    const std::array<Shape, 6> shapes = {{
        {"both slots one byte", [](const PfxBlock&, bool source, bool result) { return source && result; }},
        {"source four bytes", [](const PfxBlock&, bool source, bool result) { return !source && result; }},
        {"result four bytes", [](const PfxBlock&, bool source, bool result) { return source && !result; }},
        {"both slots four bytes", [](const PfxBlock&, bool source, bool result) { return !source && !result; }},
        {"slots below rsp", [](const PfxBlock& block, bool, bool) {
           return block.source_offset < 0 && block.result_offset < 0;
         }},
        {"a slot at rsp", [](const PfxBlock& block, bool, bool) {
           return block.source_offset == 0 || block.result_offset == 0;
         }},
    }};
    for (const PfxForm form : {PFX_FORM_A1_FLOOR, PFX_FORM_A1_CEIL, PFX_FORM_K, PFX_FORM_KS}) {
      const bool rounding = form == PFX_FORM_A1_FLOOR || form == PFX_FORM_A1_CEIL;
      if (rounding && !avx512) continue;
      bool first = true;
      for (const Shape& shape : shapes) {
        const auto row = std::ranges::find_if(PFX_BLOCKS, [&](const PfxBlock& block) {
          const int32_t scale = (rounding ? 4 : 1);
          const bool source_short = block.source_offset % scale == 0 && block.source_offset / scale >= -128
                                    && block.source_offset / scale <= 127;
          const bool result_short = block.result_offset >= -128 && block.result_offset <= 127;
          return block.form == form && std::abs(block.source_offset) < 2048 && std::abs(block.result_offset) < 2048
                 && std::abs(block.mode_offset) < 2048 && shape.fits(block, source_short, result_short);
        });
        if (row == PFX_BLOCKS.end()) {
          std::printf("T-P2: %s, %s: the table has no such row\n", FormWord(form), shape.name);
          continue;
        }
        jobs.push_back({.block = &*row, .shape = shape.name, .every_denormal = first});
        first = false;
      }
      Expect(!first, "T-P2: the table has a row of each form");
    }
    std::atomic<size_t> next_job = 0;
    std::vector<std::thread> threads;
    for (unsigned thread = 0; thread < std::clamp(std::thread::hardware_concurrency(), 1u, 8u); ++thread) {
      threads.emplace_back([&] {
        for (size_t job = next_job++; job < jobs.size(); job = next_job++) {
          RunRow(*jobs[job].block, games_bytes(jobs[job].block->fld), jobs[job].every_denormal, &jobs[job].result);
        }
      });
    }
    for (std::thread& thread : threads) {
      thread.join();
    }
    for (const RunRowJob& job : jobs) {
      const PfxBlock& block = *job.block;
      for (size_t state = 0; state < STATE_ROWS.size(); ++state) {
        const Cell cell = CellOf(block, STATE_ROWS[state]);
        if (job.result.cell_right[state]) continue;
        char what[240];
        if (cell == CELL_MUST_DIFFER && job.result.differing[state] == 0) {
          ++invalid_count;
          std::snprintf(what, sizeof(what), "INVALID: T-P2: %s %#x (%s), %s: must differ from the game's block and "
                                             "does not, so the state was not set",
                        FormWord(block.form), block.fld, job.shape, STATE_ROWS[state].name);
        } else {
          std::snprintf(what, sizeof(what), "T-P2: %s %#x (%s), %s: %llu inputs differ, first wrong %#x",
                        FormWord(block.form), block.fld, job.shape, STATE_ROWS[state].name, job.result.differing[state],
                        job.result.first_wrong[state]);
        }
        Expect(false, what);
      }
      checks += static_cast<int>(STATE_ROWS.size());
      std::printf("T-P2: %-8s %#x (%s): differing per state", FormWord(block.form), block.fld, job.shape);
      for (const uint64_t differing : job.result.differing) {
        std::printf(" %llu", differing);
      }
      std::printf("\n");
      if (job.every_denormal && (block.form == PFX_FORM_A1_FLOOR || block.form == PFX_FORM_A1_CEIL)) {
        char what[200];
        std::snprintf(what, sizeof(what), "T-P2: %s, denormals are zero: exactly the 8,388,607 %s denormals differ "
                                           "(%llu)",
                      FormWord(block.form), ((block.form == PFX_FORM_A1_FLOOR) ? "negative" : "positive"),
                      job.result.denormals_differing);
        Expect(job.result.denormals_differing == 8388607, what);
      }
    }
    if (full) {
      for (const RunRowJob& job : jobs) {
        if (!job.every_denormal) continue;
        const uint64_t differing = RunEveryInput(*job.block, games_bytes(job.block->fld));
        char what[160];
        std::snprintf(what, sizeof(what), "T-P2 -full: %s %#x: every float32 input, %llu differ", FormWord(job.block->form),
                      job.block->fld, differing);
        std::printf("%s\n", what);
        Expect(differing == 0, what);
      }
    }
  }

  // The step through the DLL's own init: one copy of the DLL per case, every row but the game code row off, the whole
  // image put back behind each case.
  {
    char exe_dir[MAX_PATH];
    GetModuleFileNameA(nullptr, exe_dir, MAX_PATH);
    *std::strrchr(exe_dir, '\\') = '\0';
    LoaderApi api = MakeApi(exe_dir, image.end);
    wchar_t exe_dir_wide[MAX_PATH];
    GetModuleFileNameW(nullptr, exe_dir_wide, MAX_PATH);
    *std::wcsrchr(exe_dir_wide, L'\\') = L'\0';
    const std::wstring cases_dir = std::wstring(exe_dir_wide) + L"\\perffix_cases";
    const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
    const std::wstring census_path = std::wstring(exe_dir_wide) + L"\\" + PERFFIX_CENSUS_FILE;
    CreateDirectoryW(cases_dir.c_str(), nullptr);
    const auto lines_with = [](const char* text) {
      const std::shared_lock lock(log_mutex);
      return std::ranges::count_if(log_lines,
                                   [text](const std::string& line) { return line.find(text) != std::string::npos; });
    };
    // The planted blocks, by what the step must say of each. Random bytes stand for PerfFix's.
    enum Plant : uint8_t { PLANT_K, PLANT_KS, PLANT_FLOOR, PLANT_CEIL, PLANT_NO_FORM, PLANT_STORE, PLANT_OTHER, PLANT_COUNT };
    std::array<size_t, PLANT_COUNT> plants = {};
    {
      const auto first_of = [](PfxForm form, size_t skip) {
        size_t seen = 0;
        for (size_t index = 0; index < PFX_BLOCKS.size(); ++index) {
          if (PFX_BLOCKS[index].form == form && seen++ == skip) return index;
        }
        return PFX_BLOCKS.size();
      };
      plants = {first_of(PFX_FORM_K, 0), first_of(PFX_FORM_KS, 0), first_of(PFX_FORM_A1_FLOOR, 0),
                first_of(PFX_FORM_A1_CEIL, 0), first_of(PFX_FORM_NONE, 0), first_of(PFX_FORM_K, 1),
                first_of(PFX_FORM_A1_FLOOR, 1)};
      if (std::ranges::find(plants, PFX_BLOCKS.size()) != plants.end()) {
        std::printf("FAIL: the table lacks a form the cases plant\n");
        return 1;
      }
    }
    std::array<std::vector<uint8_t>, PLANT_COUNT> planted_bytes;
    std::mt19937 random(0x16c);
    for (size_t plant = 0; plant < PLANT_COUNT; ++plant) {
      planted_bytes[plant].resize(PFX_BLOCKS[plants[plant]].length);
      std::ranges::generate(planted_bytes[plant], [&random] { return static_cast<uint8_t>(random()); });
    }
    const auto planted_hash = [&](size_t plant) {
      return battle_step::Fnv1a<uint64_t>(planted_bytes[plant].data(), planted_bytes[plant].size());
    };
    // A copy's own table and its expected text hash, found in the loaded copy by their bytes.
    const auto find_in_copy = [](const Plugin& plugin, const void* bytes, size_t size, std::vector<uint8_t*>* found) {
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
          if (std::memcmp(at, bytes, size) == 0) found->push_back(at);
        }
      }
    };
    const auto write_copy = [](uint8_t* at, const void* bytes, size_t size) {
      DWORD protection = 0;
      VirtualProtect(at, size, PAGE_EXECUTE_READWRITE, &protection);
      std::memcpy(at, bytes, size);
      VirtualProtect(at, size, protection, &protection);
      FlushInstructionCache(GetCurrentProcess(), at, size);
    };

    enum Module : uint8_t { MODULE_NONE, MODULE_OTHER, MODULE_771 };
    enum Start : uint8_t { START_NONE, START_INTACT, START_ALL_PUT_BACK, START_ONE_PUT_BACK, START_K_GAMES, START_KS_GAMES,
                           START_RANDOM, START_FP_STATE, START_ALL_PUT_BACK_FP_STATE };
    struct DllCase {
      const wchar_t* folder;
      Module module = MODULE_771;
      bool pins = true;
      bool plant = true;
      const wchar_t* blocks_key = nullptr;      // PerfFixBlocks
      const wchar_t* avx512_key = nullptr;      // GameCodeAvx512
      const wchar_t* game_code_key = nullptr;   // FasterGameCpuCode
      bool row = true;                          // the game code row's install key
      bool row_refused = false;                 // every group of the row out
      bool census = false;
      bool patch_refused = false;               // the loader refuses the write at the floor block
      DWORD64 (WINAPI* xstate)() = nullptr;     // the copy's GetEnabledXStateFeatures (nullptr: kernel32's)
      const char* off = nullptr;                // the step's "nothing written" word (nullptr: it writes)
      const char* avx512_off = nullptr;         // the line's AVX-512 word (nullptr: the rounding form is written)
      Start start = START_NONE;
      uint16_t x87 = 0;                         // init's thread's x87 control word (0: the test thread's own)
      uint32_t mxcsr = 0;                       // and its MXCSR (0: the test thread's own)
    };
    // The floating-point control state of this thread, as Windows started it; a case's own around the plugin's calls.
    // fnclex first: a sticky flag must not trap when a case unmasks its exception.
    const auto set_x87_control = [](uint16_t word) { __asm__ volatile("fnclex; fldcw %0" : : "m"(word)); };
    uint16_t own_x87 = 0;
    __asm__ volatile("fnstcw %0" : "=m"(own_x87));
    const uint32_t own_mxcsr = _mm_getcsr();
    Expect((own_x87 & 0xc3f) == 0x3f && (own_mxcsr & 0x1fc0) == 0x1f80,
           "the test thread's floating-point state is the default");
    const auto xstate_7 = []() -> DWORD64 { return 0x7; };
    const auto xstate_67 = []() -> DWORD64 { return 0x67; };
    const auto xstate_e7 = []() -> DWORD64 { return 0xe7; };
    const bool cpu_bit = isa.avx512f != cpu_isa::ISA_NO_CPU_BIT;
    const char* no_bit_word = "no AVX-512F";
    const DllCase cases[] = {
        {.folder = L"no_module", .module = MODULE_NONE, .off = "PerfFix not loaded"},
        {.folder = L"census_no_module", .module = MODULE_NONE, .plant = false, .blocks_key = L"0",
         .game_code_key = L"0", .census = true},
        {.folder = L"other_version", .module = MODULE_OTHER, .off = "PerfFix is not 7.7.1 (text "},
        {.folder = L"no_pins", .pins = false, .off = "no 7.7.1 pins yet, checked only"},
        {.folder = L"xstate_7", .xstate = xstate_7, .avx512_off = (cpu_bit ? "no AVX-512 state" : no_bit_word)},
        {.folder = L"xstate_67", .xstate = xstate_67, .avx512_off = (cpu_bit ? "no AVX-512 state" : no_bit_word)},
        {.folder = L"xstate_e7", .xstate = xstate_e7, .avx512_off = (cpu_bit ? nullptr : no_bit_word),
         .start = START_INTACT},
        {.folder = L"avx512_key_0", .avx512_key = L"0", .xstate = xstate_e7, .avx512_off = "the key"},
        {.folder = L"blocks_key_0", .blocks_key = L"0", .off = "switched off"},
        {.folder = L"game_code_key_0", .game_code_key = L"0", .off = "checked only"},
        {.folder = L"row_0", .row = false, .off = "the game code row is out"},
        {.folder = L"row_refused", .row_refused = true, .off = "the game code row is refused"},
        {.folder = L"census", .blocks_key = L"0", .game_code_key = L"0", .census = true},
        {.folder = L"patch_refused", .patch_refused = true, .xstate = xstate_e7,
         .avx512_off = (cpu_bit ? nullptr : no_bit_word)},
        {.folder = L"start_all_put_back", .xstate = xstate_e7, .avx512_off = (cpu_bit ? nullptr : no_bit_word),
         .start = START_ALL_PUT_BACK},
        {.folder = L"start_one_put_back", .xstate = xstate_e7, .avx512_off = (cpu_bit ? nullptr : no_bit_word),
         .start = START_ONE_PUT_BACK},
        {.folder = L"start_k_games", .xstate = xstate_e7, .avx512_off = (cpu_bit ? nullptr : no_bit_word),
         .start = START_K_GAMES},
        {.folder = L"start_ks_games", .xstate = xstate_e7, .avx512_off = (cpu_bit ? nullptr : no_bit_word),
         .start = START_KS_GAMES},
        {.folder = L"start_random", .xstate = xstate_e7, .avx512_off = (cpu_bit ? nullptr : no_bit_word),
         .start = START_RANDOM},
        // The floating-point state gate: init's thread off the default writes nothing (the x87 rounding mode; an x87
        // exception unmasked; MXCSR's denormals-are-zero); precision control does not count.
        {.folder = L"fp_x87_down", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x67f, mxcsr 0x1f", .x87 = 0x67f},
        {.folder = L"fp_x87_unmasked", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x27e, mxcsr 0x1f", .x87 = 0x27e},
        {.folder = L"fp_daz", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x27f, mxcsr 0x1f", .mxcsr = 0x1fc0},
        {.folder = L"fp_precision", .xstate = xstate_e7, .avx512_off = (cpu_bit ? nullptr : no_bit_word), .x87 = 0x37f},
        {.folder = L"start_fp_state", .xstate = xstate_e7, .avx512_off = (cpu_bit ? nullptr : no_bit_word),
         .start = START_FP_STATE},
        // Each other x87 mask bit alone (bits 1-5), each MXCSR exception unmasked alone (bits 7-12: the rest of init
        // runs in the case's state, and its own float code must not trap: the square root probe's inputs raise the
        // invalid, denormal and inexact ones, and it masks them for its length), and what does not count in MXCSR:
        // its rounding, flush-to-zero and the six sticky flags.
        {.folder = L"fp_x87_unmasked_1", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x27d, mxcsr 0x1f", .x87 = 0x27d},
        {.folder = L"fp_x87_unmasked_2", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x27b, mxcsr 0x1f", .x87 = 0x27b},
        {.folder = L"fp_x87_unmasked_3", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x277, mxcsr 0x1f", .x87 = 0x277},
        {.folder = L"fp_x87_unmasked_4", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x26f, mxcsr 0x1f", .x87 = 0x26f},
        {.folder = L"fp_x87_unmasked_5", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x25f, mxcsr 0x1f", .x87 = 0x25f},
        {.folder = L"fp_mxcsr_unmasked", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x27f, mxcsr 0x1d", .mxcsr = 0x1d80},
        {.folder = L"fp_mxcsr_unmasked_invalid", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x27f, mxcsr 0x1f", .mxcsr = 0x1f00},
        {.folder = L"fp_mxcsr_unmasked_denormal", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x27f, mxcsr 0x1e", .mxcsr = 0x1e80},
        {.folder = L"fp_mxcsr_unmasked_overflow", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x27f, mxcsr 0x1b", .mxcsr = 0x1b80},
        {.folder = L"fp_mxcsr_unmasked_underflow", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x27f, mxcsr 0x17", .mxcsr = 0x1780},
        {.folder = L"fp_mxcsr_unmasked_precision", .xstate = xstate_e7,
         .off = "floating-point state not the default (x87 0x27f, mxcsr 0xf", .mxcsr = 0x0f80},
        {.folder = L"fp_mxcsr_free", .xstate = xstate_e7, .avx512_off = (cpu_bit ? nullptr : no_bit_word),
         .mxcsr = 0xffbf},
        {.folder = L"start_all_put_back_fp_state", .xstate = xstate_e7, .avx512_off = (cpu_bit ? nullptr : no_bit_word),
         .start = START_ALL_PUT_BACK_FP_STATE},
        // The census needs the game code row in (P-1) and nothing else: not the default floating-point state either.
        {.folder = L"census_row_0", .row = false, .census = true, .off = "the game code row is out"},
        {.folder = L"census_row_refused", .row_refused = true, .census = true, .off = "the game code row is refused"},
        {.folder = L"census_fp_state", .blocks_key = L"0", .census = true, .x87 = 0xa7f},
    };
    static uintptr_t refused_block = 0;
    HMODULE stand_in = nullptr;
    uint64_t stand_in_hash = 0;
    uint32_t default_rows = 0;
    ptrdiff_t default_group_lines = 0;
    for (const DllCase& dll_case : cases) {
      char what[400];
      const auto expect = [&](bool ok, const char* text) {
        std::snprintf(what, sizeof(what), "case %ls: %s", dll_case.folder, text);
        Expect(ok, what);
      };
      // I-P2 / I-P7, the module: none; then a stand-in named perffix64.dll (a copy of the plugin's own DLL, mapped
      // without its imports) whose text is no version's.
      if (dll_case.module != MODULE_NONE && stand_in == nullptr) {
        uint64_t no_hash = 1;
        Expect(perffix_module::PerfFixModuleState(&no_hash) == perffix_module::PERFFIX_NOT_LOADED && no_hash == 0,
               "I-P7: without a module named perffix64.dll the state is not loaded");
        const std::wstring stand_in_dir = cases_dir + L"\\stand_in";
        CreateDirectoryW(stand_in_dir.c_str(), nullptr);
        const std::wstring stand_in_path = stand_in_dir + L"\\perffix64.dll";
        Expect(CopyFileW(argv[1], stand_in_path.c_str(), FALSE) != FALSE, "a stand-in for PerfFix's module");
        stand_in = LoadLibraryExW(stand_in_path.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
        Expect(stand_in != nullptr, "the stand-in module loads");
        Expect(perffix_module::PerfFixModuleState(&stand_in_hash) == perffix_module::PERFFIX_OTHER_VERSION
                   && stand_in_hash != 0 && stand_in_hash != PERFFIX_771_TEXT_HASH,
               "I-P7: a module named perffix64.dll with another text is another version");
        if (stand_in == nullptr) break;
      }
      DeleteFileW(ini_path.c_str());
      DeleteFileW(census_path.c_str());
      WritePrivateProfileStringW(INI_SECTION, INI_TWEAKS, L"0", ini_path.c_str());
      for (uint32_t row = 0; row < ROW_COUNT; ++row) {
        if (row == ROW_GAME_CODE && dll_case.row) continue;
        WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[row], L"0", ini_path.c_str());
      }
      if (dll_case.census) {
        WritePrivateProfileStringW(INI_SECTION, INI_PERFFIX_CENSUS, L"1", ini_path.c_str());
      }
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PERFFIX_BLOCKS, dll_case.blocks_key, ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_GAME_CODE_AVX512, dll_case.avx512_key, ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FASTER_GAME_CODE, dll_case.game_code_key, ini_path.c_str());
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SOLDIER_POOL, L"0", ini_path.c_str());
      if (dll_case.plant) {
        for (size_t plant = 0; plant < PLANT_COUNT; ++plant) {
          std::memcpy(At(PFX_BLOCKS[plants[plant]].fld), planted_bytes[plant].data(), planted_bytes[plant].size());
        }
        // The mode store's immediate: another mode.
        *At(PFX_BLOCKS[plants[PLANT_STORE]].fld - 1) ^= 0x08;
      }
      if (dll_case.row_refused) {
        for (const Site& site : SITES) {
          if (site.row == ROW_GAME_CODE) *At(site.address) ^= 0x40;
        }
      }
      const std::vector<uint8_t> before_init(At(GAME_LO), At(image.end));
      const std::wstring directory = cases_dir + L"\\" + dll_case.folder;
      CreateDirectoryW(directory.c_str(), nullptr);
      const std::wstring target = directory + L"\\" + MODULE_NAME;
      Expect(CopyFileW(argv[1], target.c_str(), FALSE) != FALSE, "a copy of the plugin DLL");
      const Plugin plugin = LoadPlugin(target.c_str());
      if (plugin.init == nullptr) continue;
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
        loader_sites.clear();
      }
      if (dll_case.module == MODULE_771) {
        std::vector<uint8_t*> hashes;
        find_in_copy(plugin, &PERFFIX_771_TEXT_HASH, sizeof(PERFFIX_771_TEXT_HASH), &hashes);
        expect(!hashes.empty(), "the copy holds the expected text hash");
        for (uint8_t* hash : hashes) {
          write_copy(hash, &stand_in_hash, sizeof(stand_in_hash));
        }
      }
      // The copy's table: the planted blocks' pins are the plants' hashes (the table's own pins are PerfFix 7.7.1's,
      // from the census start; no block of the game file has them, so every other row reads as the game's own).
      // Without pins (a table before the census start) every pin is 0.
      std::vector<uint8_t*> tables;
      find_in_copy(plugin, PFX_BLOCKS.data(), 4 * sizeof(PfxBlock), &tables);
      expect(tables.size() == 1, "the copy holds the table once");
      if (tables.size() != 1) continue;
      if (dll_case.pins) {
        for (size_t plant = 0; plant < PLANT_COUNT; ++plant) {
          const uint64_t pin = ((plant == PLANT_OTHER) ? 0x1234 : planted_hash(plant));
          write_copy(tables[0] + (plants[plant] * sizeof(PfxBlock)) + offsetof(PfxBlock, his_hash), &pin, sizeof(pin));
        }
      } else {
        std::vector<PfxBlock> no_pins(PFX_BLOCKS.begin(), PFX_BLOCKS.end());
        for (PfxBlock& block : no_pins) {
          block.his_hash = 0;
        }
        write_copy(tables[0], no_pins.data(), no_pins.size() * sizeof(PfxBlock));
      }
      if (dll_case.xstate != nullptr) {
        expect(SwapImport(plugin, "GetEnabledXStateFeatures", reinterpret_cast<void*>(dll_case.xstate)),
               "C-I: the copy imports GetEnabledXStateFeatures");
      }
      refused_block = (dll_case.patch_refused ? PFX_BLOCKS[plants[PLANT_FLOOR]].fld : 0);
      refused_patch = [](uintptr_t at) { return at == refused_block; };
      if (dll_case.x87 != 0) {
        set_x87_control(dll_case.x87);
      }
      if (dll_case.mxcsr != 0) {
        _mm_setcsr(dll_case.mxcsr);
      }
      const int init_result = plugin.init(&api);
      const uint32_t mxcsr_after_init = _mm_getcsr();
      set_x87_control(own_x87);
      _mm_setcsr(own_mxcsr);
      expect(init_result == 0, "init accepts the game");
      if (dll_case.mxcsr != 0) {
        // The square root probe ran with MXCSR's exceptions masked (an unmasked case came back at all), found the
        // loader's function to be sqrtss in the case's rounding and denormal bits, and put MXCSR back: every bit
        // but the sticky flags is the case's.
        expect(lines_with(" us, shim attila64+") == 1 && (mxcsr_after_init & 0xffc0) == (dll_case.mxcsr & 0xffc0),
               "init's square root probe runs in the case's MXCSR with its exceptions masked, and puts MXCSR back");
      }
      refused_patch = nullptr;

      const uint32_t rows = plugin.block->rows_applied;
      const ptrdiff_t group_lines = lines_with("groups in");
      if (default_rows == 0 && dll_case.row && !dll_case.row_refused) {
        default_rows = rows;
        default_group_lines = group_lines;
        expect((rows & RowBit(ROW_GAME_CODE)) != 0, "the game code row is in on this image");
      } else if (dll_case.row && !dll_case.row_refused) {
        expect(rows == default_rows && group_lines == default_group_lines,
               "the step changes no row and no group (the first case's rows and groups line)");
      }
      if (dll_case.row_refused) {
        expect((rows & RowBit(ROW_GAME_CODE)) == 0 && (plugin.block->rows_refused & RowBit(ROW_GAME_CODE)) != 0,
               "I-P1b: with every group out the row is refused, by its groups alone");
      }
      // What the step wrote, block by block.
      const auto block_is = [&](size_t plant, const uint8_t* bytes) {
        const PfxBlock& block = PFX_BLOCKS[plants[plant]];
        return std::memcmp(At(block.fld), bytes, block.length) == 0;
      };
      const auto ours = [&](size_t plant) {
        return block_is(plant, game_code::EncodePfxBlock(PFX_BLOCKS[plants[plant]]).bytes.data());
      };
      const auto untouched = [&](size_t plant) {
        return block_is(plant, before_init.data() + (PFX_BLOCKS[plants[plant]].fld - GAME_LO));
      };
      size_t spans_changed = 0;
      for (const PfxBlock& block : PFX_BLOCKS) {
        const uintptr_t span = uintptr_t{block.fld} - block.store_back;
        spans_changed += ((std::memcmp(At(span), before_init.data() + (span - GAME_LO),
                                       size_t{block.store_back} + block.length)
                           != 0)
                              ? 1
                              : 0);
      }
      const bool rounding_written = dll_case.avx512_off == nullptr;
      const bool floor_written = rounding_written && !dll_case.patch_refused;
      if (dll_case.off != nullptr) {
        char line[160];
        std::snprintf(line, sizeof(line), "perffix blocks: %s", dll_case.off);
        expect(lines_with(line) == 1 && lines_with("perffix blocks:") == 1 && lines_with(", nothing written") >= 1
                   && spans_changed == 0,
               "the step's one line says why, and no block is written");
        expect(GetFileAttributesW(census_path.c_str()) == INVALID_FILE_ATTRIBUTES,
               "I-P6: a step that says why it is off writes no census file (the census needs the game code row in)");
        if (dll_case.module == MODULE_OTHER) {
          std::snprintf(line, sizeof(line), "perffix blocks: PerfFix is not 7.7.1 (text %016llx), nothing written",
                        stand_in_hash);
          expect(lines_with(line) == 1, "I-P2: the line names the other version's text hash");
        }
      } else if (dll_case.census) {
        // I-P6: the census arm, whatever the other keys and the thread's state say: every row in the file, no block
        // written; its line carries the thread's control words.
        char state_words[48];
        std::snprintf(state_words, sizeof(state_words), "; x87 %#x, mxcsr 0x",
                      uint32_t{(dll_case.x87 != 0) ? dll_case.x87 : own_x87});
        expect(lines_with(state_words) == 1, "I-P6: the census line names init's thread's floating-point state");
        std::ifstream file(census_path);
        std::string line;
        std::getline(file, line);
        char header[64];
        std::snprintf(header, sizeof(header), "# perffix text %016llx", stand_in_hash);
        expect(line == ((dll_case.module == MODULE_NONE) ? "# perffix not loaded" : header),
               "I-P6: the census file's header names the module's text, or says not loaded");
        std::getline(file, line);
        size_t rows_read = 0;
        size_t not_game = 0;
        size_t stores_changed = 0;
        bool rows_right = line == "fld\tstore\thash\tstate";
        for (; std::getline(file, line); ++rows_read) {
          if (rows_read >= PFX_BLOCKS.size()) continue;
          const PfxBlock& block = PFX_BLOCKS[rows_read];
          const uint64_t hash = battle_step::Fnv1a<uint64_t>(At(block.fld), block.length);
          const bool store_changed = dll_case.plant && rows_read == plants[PLANT_STORE];
          char row_text[96];
          std::snprintf(row_text, sizeof(row_text), "%#x\t%s\t%016llx\t%s", block.fld,
                        (store_changed ? "changed" : "game"), hash, ((hash == block.game_hash) ? "GAME" : "NOT_GAME"));
          rows_right = rows_right && line == row_text;
          not_game += ((hash != block.game_hash) ? 1 : 0);
          stores_changed += (store_changed ? 1 : 0);
        }
        expect(rows_right && rows_read == PFX_BLOCKS.size(),
               "I-P6: one row per block of the table: its address, store, hash and state");
        expect(not_game == (dll_case.plant ? size_t{PLANT_COUNT} : 0) && stores_changed == (dll_case.plant ? 1 : 0),
               "I-P6: the planted blocks are the rows that are not the game's (none without PerfFix)");
        expect(spans_changed == 0 && lines_with("perffix blocks: census of 2665 rows") == 1
                   && lines_with("perffix blocks:") == 1,
               "I-P6: the census writes no block and its one line");
        file.close();
        DeleteFileW(census_path.c_str());
      } else {
        // I-P1, I-P3, C-I: the pinned blocks with the rounding form are written, each one alone; his chop blocks (K,
        // K-S) stay his, pinned or not; the line's counts are exact.
        expect(untouched(PLANT_K) && untouched(PLANT_KS) && ours(PLANT_FLOOR) == floor_written
                   && ours(PLANT_CEIL) == rounding_written && untouched(PLANT_NO_FORM) && untouched(PLANT_STORE)
                   && untouched(PLANT_OTHER) && (floor_written || untouched(PLANT_FLOOR))
                   && (rounding_written || untouched(PLANT_CEIL))
                   && spans_changed == (floor_written ? 1u : 0u) + (rounding_written ? 1u : 0u),
               "exactly the pinned blocks whose rounding form may be used are written, with the encoder's bytes; no "
               "chop block (K, K-S) is written");
        char avx512_words[64] = {};
        if (dll_case.avx512_off != nullptr) {
          std::snprintf(avx512_words, sizeof(avx512_words), ", AVX-512 off: %s", dll_case.avx512_off);
        }
        char line[400];
        std::snprintf(line, sizeof(line),
                      "perffix blocks: PerfFix 7.7.1 (text %016llx): A1 %d of %td written, K 0 of %td written, K-S 0 of "
                      "%td written, the game's own %zu, his kept %d, changed 2 (first %#x), write failed %d%s",
                      stand_in_hash, (floor_written ? 1 : 0) + (rounding_written ? 1 : 0),
                      std::ranges::count(PFX_BLOCKS, PFX_FORM_A1_FLOOR, &PfxBlock::form)
                          + std::ranges::count(PFX_BLOCKS, PFX_FORM_A1_CEIL, &PfxBlock::form),
                      std::ranges::count(PFX_BLOCKS, PFX_FORM_K, &PfxBlock::form),
                      std::ranges::count(PFX_BLOCKS, PFX_FORM_KS, &PfxBlock::form), PFX_BLOCKS.size() - PLANT_COUNT,
                      (rounding_written ? 3 : 5), std::min(PFX_BLOCKS[plants[PLANT_STORE]].fld, PFX_BLOCKS[plants[PLANT_OTHER]].fld),
                      ((rounding_written && !floor_written) ? 1 : 0), avx512_words);
        const std::shared_lock lock(log_mutex);
        const bool line_exact = std::ranges::count_if(log_lines, [&line](const std::string& logged) {
          return logged == std::string("renodx_attila64: ") + line;
        }) == 1;
        std::snprintf(what, sizeof(what), "case %ls: the step's line is exactly: %s", dll_case.folder, line);
        Expect(line_exact, what);
      }
      // I-P4: the game's start.
      if (dll_case.start != START_NONE && rounding_written) {
        const auto games_block = [&](size_t plant) {
          const PfxBlock& block = PFX_BLOCKS[plants[plant]];
          std::memcpy(At(block.fld), mapped.data() + (block.fld - GAME_LO), block.length);
        };
        const char* line = "perffix blocks at game start: 2 ours, 0 put back by PerfFix, 0 changed";
        bool row_changed = false;
        bool line_goes_on = false;
        char changed_line[160];
        switch (dll_case.start) {
          case START_FP_STATE:
            // The game's start on a thread that rounds up: the rounding blocks of ours give other integers there.
            line = "perffix blocks at game start: 2 ours, 0 put back by PerfFix, 0 changed, floating-point state not the "
                   "default (x87 0xa7f, mxcsr 0x1f";
            line_goes_on = true;
            row_changed = true;
            set_x87_control(0xa7f);
            break;
          case START_ALL_PUT_BACK:
          case START_ALL_PUT_BACK_FP_STATE:
            games_block(PLANT_FLOOR);
            games_block(PLANT_CEIL);
            line = "perffix blocks at game start: 0 ours, 2 put back by PerfFix, 0 changed";
            if (dll_case.start == START_ALL_PUT_BACK_FP_STATE) {
              // No block of ours stands: the thread's state is not asked.
              set_x87_control(0xa7f);
            }
            break;
          case START_ONE_PUT_BACK:
            games_block(PLANT_CEIL);
            line = "perffix blocks at game start: 1 ours, 1 put back by PerfFix, 0 changed, partly put back";
            break;
          case START_K_GAMES:
          case START_KS_GAMES:
            // His chop block with the game's bytes again: not ours, so the game's start does not look at it.
            games_block((dll_case.start == START_K_GAMES) ? PLANT_K : PLANT_KS);
            break;
          case START_RANDOM:
            *At(PFX_BLOCKS[plants[PLANT_FLOOR]].fld + 3) ^= 0x21;
            std::snprintf(changed_line, sizeof(changed_line),
                          "perffix blocks at game start: 1 ours, 0 put back by PerfFix, 1 changed (first %#x)",
                          PFX_BLOCKS[plants[PLANT_FLOOR]].fld);
            line = changed_line;
            row_changed = true;
            break;
          default: break;
        }
        plugin.game_started(&api);
        set_x87_control(own_x87);
        const std::shared_lock lock(log_mutex);
        const bool line_exact = std::ranges::count_if(log_lines, [line, line_goes_on](const std::string& logged) {
          const std::string expected = std::string("renodx_attila64: ") + line;
          return (line_goes_on ? logged.starts_with(expected) : logged == expected);
        }) == 1;
        std::snprintf(what, sizeof(what), "case %ls: I-P4: the game's start says exactly: %s; the row %s", dll_case.folder,
                      line, (row_changed ? "counts as changed" : "does not count as changed"));
        Expect(line_exact
                   && ((plugin.block->rows_changed.load() & RowBit(ROW_GAME_CODE)) != 0) == row_changed,
               what);
      } else if (dll_case.start != START_NONE) {
        ++invalid_count;
        std::printf("INVALID: case %ls: I-P4 needs the rounding form written (no AVX-512 here)\n", dll_case.folder);
      }
      std::memcpy(At(GAME_LO), mapped.data(), mapped.size());
    }
    DeleteFileW(ini_path.c_str());
  }

  if (invalid_count != 0) {
    failures += invalid_count;
    std::printf("INVALID: %d part(s) of this test prove nothing as run\n", invalid_count);
  }
  std::printf("%s: %d checks, %d failure(s)%s\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures,
              (avx512 ? "" : ", A1 SKIPPED (no AVX-512)"));
  return failures + (avx512 ? 0 : 1);
}
