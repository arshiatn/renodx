/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <intrin.h>

#include <cstdint>

// The one reader of the CPU's instruction sets for the plugin, the add-on's CPU page and the tests: the CPU's own
// bits from CPUID, and what Windows saves and restores of the wider registers from GetEnabledXStateFeatures (kernel32;
// no XGETBV, so no compiler flag and no inline assembly).
// Rule: Intel SDM Vol. 1 14.3 "Detection of AVX instructions" and 14.7.1 "Detection of AVX2" (CPUID.1:ECX.AVX[bit 28],
// CPUID.(EAX=7,ECX=0):EBX.AVX2[bit 5], and the system saving XMM and YMM state); AMD64 APM Vol. 3, CPUID (the same
// leaves and bits); Microsoft Learn, GetEnabledXStateFeatures. AVX-512: Intel SDM Vol. 1 15.2 "Detection of AVX-512
// Foundation instructions" (CPUID.(EAX=7,ECX=0):EBX.AVX512F[bit 16], and the system saving the opmask, ZMM_Hi256 and
// Hi16_ZMM state on top of XMM and YMM). AVX-512VL (EVEX code on 128-bit and 256-bit registers): the same section,
// CPUID.(EAX=7,ECX=0):EBX.AVX512VL[bit 31] on top of AVX-512F. SSE4.1: Intel SDM Vol. 1 12.12.2 "Checking for SSE4.1
// Support" (CPUID.1:ECX.SSE4_1[bit 19]); its instructions use the XMM registers alone, whose state every 64-bit
// Windows saves, so it has no system state to ask for.
// Each instruction set is a field of IsaSupport that lands with its first caller.
namespace twattila::attila64_plugin::cpu_isa {

struct CpuFeatures {
  uint32_t max_leaf = 0;
  uint32_t leaf1_ecx = 0;
  uint32_t leaf7_ebx = 0;
  uint64_t enabled_state = 0;
};

// Why a set cannot be used: the CPU lacks it, or the CPU has it and Windows keeps its register state off.
enum IsaState : uint8_t { ISA_NO_CPU_BIT, ISA_NO_SYSTEM_STATE, ISA_USABLE };

struct IsaSupport {
  IsaState avx2 = ISA_NO_CPU_BIT;
  IsaState avx512f = ISA_NO_CPU_BIT;
  // EVEX code on ymm0-15 that also uses AVX2 instructions: AVX-512F, AVX2 and the VL bit; the reason is the first one
  // of the three that is missing, in that order.
  IsaState avx512vl = ISA_NO_CPU_BIT;
  IsaState sse41 = ISA_NO_CPU_BIT;
};

inline constexpr uint32_t LEAF1_ECX_AVX = 1u << 28;
inline constexpr uint32_t LEAF7_EBX_AVX2 = 1u << 5;
inline constexpr uint32_t LEAF7_EBX_AVX512F = 1u << 16;
inline constexpr uint32_t LEAF7_EBX_AVX512VL = 1u << 31;
inline constexpr uint32_t LEAF1_ECX_SSE41 = 1u << 19;

// The CPU bits first: a missing bit (or no leaf 7 for a leaf-7 set) is ISA_NO_CPU_BIT. SSE4.1 is its bit alone.
[[nodiscard]] constexpr IsaSupport SupportedIsa(const CpuFeatures& features) {
  IsaState avx2 = ISA_NO_CPU_BIT;
  if (features.max_leaf >= 7 && (features.leaf1_ecx & LEAF1_ECX_AVX) != 0
      && (features.leaf7_ebx & LEAF7_EBX_AVX2) != 0) {
    const uint64_t ymm_state = XSTATE_MASK_LEGACY_SSE | XSTATE_MASK_AVX;
    avx2 = (((features.enabled_state & ymm_state) == ymm_state) ? ISA_USABLE : ISA_NO_SYSTEM_STATE);
  }
  IsaState avx512f = ISA_NO_CPU_BIT;
  if (features.max_leaf >= 7 && (features.leaf7_ebx & LEAF7_EBX_AVX512F) != 0) {
    const uint64_t zmm_state = XSTATE_MASK_LEGACY_SSE | XSTATE_MASK_AVX | XSTATE_MASK_AVX512;
    avx512f = (((features.enabled_state & zmm_state) == zmm_state) ? ISA_USABLE : ISA_NO_SYSTEM_STATE);
  }
  IsaState avx512vl = ISA_NO_CPU_BIT;
  if (avx512f != ISA_USABLE) {
    avx512vl = avx512f;
  } else if (avx2 != ISA_USABLE) {
    avx512vl = avx2;
  } else if ((features.leaf7_ebx & LEAF7_EBX_AVX512VL) != 0) {
    avx512vl = ISA_USABLE;
  }
  return {.avx2 = avx2,
          .avx512f = avx512f,
          .avx512vl = avx512vl,
          .sse41 = (((features.leaf1_ecx & LEAF1_ECX_SSE41) != 0) ? ISA_USABLE : ISA_NO_CPU_BIT)};
}

[[nodiscard]] inline CpuFeatures ReadCpuFeatures() {
  int leaf0[4] = {};
  __cpuid(leaf0, 0);
  int leaf1[4] = {};
  __cpuid(leaf1, 1);
  int leaf7[4] = {};
  if (leaf0[0] >= 7) {
    __cpuidex(leaf7, 7, 0);
  }
  return {.max_leaf = static_cast<uint32_t>(leaf0[0]),
          .leaf1_ecx = static_cast<uint32_t>(leaf1[2]),
          .leaf7_ebx = static_cast<uint32_t>(leaf7[1]),
          .enabled_state = GetEnabledXStateFeatures()};
}

// How an instruction-set row of the add-on's CPU page shows for a state: hidden where the CPU lacks the set, shown
// greyed with the tooltip where Windows keeps it off, else shown and enabled. Its callers: the add-on's AVX2 rows (AVX2
// Game Code, Faster Line Of Sight), its AVX-512 row (through perffix_module.hpp's rule where AVX-512VL is not usable)
// and its Faster Engine Fix Conversions row (through that rule).
struct IsaRow {
  bool shown = false;
  bool enabled = false;
  const char* greyed_tooltip = nullptr;
};

[[nodiscard]] constexpr IsaRow IsaRowFor(IsaState state) {
  switch (state) {
    case ISA_NO_SYSTEM_STATE: return {.shown = true, .enabled = false, .greyed_tooltip = "Windows has this turned off."};
    case ISA_USABLE:          return {.shown = true, .enabled = true};
    default:                  return {};
  }
}

}  // namespace twattila::attila64_plugin::cpu_isa
