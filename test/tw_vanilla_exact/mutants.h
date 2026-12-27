// Deliberately wrong copies of a game's shader bytes (hdr-review-rules.md, "Vanilla exact first": a wrong copy must
// fail), re-signed so the runtime takes them: tw_vanilla_exact's control and constant mutants, tw_psychov35 part 6's.
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "src/games/twattila/dxbc.hpp"

namespace mutants {

// The instructions of a program after its declarations, as (offset, length).
inline std::vector<std::pair<size_t, size_t>> Instructions(const std::vector<uint32_t>& tokens) {
  std::vector<std::pair<size_t, size_t>> list;
  size_t temps_at = 0;
  size_t at = twattila::dxbc::internal::FirstInstruction(tokens, &temps_at);
  while (at != 0 && at < tokens.size()) {
    const size_t length = twattila::dxbc::Length(tokens, at);
    if (length == 0) break;
    if ((tokens[at] & 0x7FF) != twattila::dxbc::OP_CUSTOMDATA) list.emplace_back(at, length);
    at += length;
  }
  return list;
}

// The game's bytes with every write to an output or a UAV reading other components (whichever branch runs), in each
// of its register sources that allows it (one alone can be a no-op: a grey colour's x <-> y, a condition true in both
// components; Expeditions' godrays01, Ryse's taa00 at 4K): a swizzle of two components or more has slot x swapped with the first slot
// holding another component (r0.xyzx -> r0.yxzx, r0.xxxw -> r0.wxxx); one component selected or replicated (r0.x,
// r0.xxxx) becomes the next component of the same register that the instruction reads, for a temp one written
// before it outside any branch, loop or subroutine, for a constant buffer any (mul o0.xyz, r0.xxxx, r0.yyyy ->
// r0.yyyy, r0.yyyy; mov o0.w, cb3[3].x -> cb3[3].y). Never a
// component that may be unwritten: undefined (R-622: WARP reads 0, the RTX 5090 the same picture as the game's in
// Ryse's video00 / 01). A dot product's second source keeps the slots its first had swapped: both swapped give the same
// sum (Attila's t01 - t08, dp4 o0.x, r1.xyzw, cb3[2].xyzw: their colours stood, only alpha changed). Empty: no such write.
inline std::vector<uint8_t> SwapOutputSwizzle(const std::vector<uint8_t>& code) {
  constexpr uint32_t TEMP = 0;
  constexpr uint32_t OUTPUT = 2;
  constexpr uint32_t CONSTANT_BUFFER = 8;
  constexpr uint32_t UAV = 30;
  twattila::dxbc::Program program = twattila::dxbc::Read(code);
  if (program.tokens.empty()) return {};
  bool changed = false;
  std::map<uint32_t, uint32_t> written;  // a temp's components every run has written so far
  int depth = 0;                         // if / loop / switch nesting; past a label (subroutines) never 0 again
  for (const auto [at, length] : Instructions(program.tokens)) {
    const uint32_t opcode = program.tokens[at] & 0x7FF;
    // D3D10_SB_OPCODE_IF, LOOP, SWITCH, ENDIF, ENDLOOP, ENDSWITCH, LABEL
    if (opcode == 31 || opcode == 48 || opcode == 76) ++depth;
    if (opcode >= 21 && opcode <= 23) --depth;
    if (opcode == 44) depth = 1 << 20;
    const size_t end = at + length;
    size_t next = twattila::dxbc::internal::FirstOperand(program.tokens, at);
    twattila::dxbc::Operand destination;
    if (twattila::dxbc::ParseOperand(program.tokens, next, end, &destination) == 0) continue;
    if (destination.type == TEMP && destination.mode == 0 && !destination.relative && depth == 0) {
      written[destination.index[0]] |= destination.select & 0xF;
    }
    if (destination.type != OUTPUT && destination.type != UAV) continue;
    next += destination.length;
    std::vector<twattila::dxbc::Operand> sources;
    for (twattila::dxbc::Operand source; next < end; next += source.length) {
      if (twattila::dxbc::ParseOperand(program.tokens, next, end, &source) == 0) break;
      if (source.type == twattila::dxbc::OPERAND_IMMEDIATE || source.relative) continue;
      if (source.mode == 1 || source.mode == 2) sources.push_back(source);
    }
    const bool dot = opcode >= 15 && opcode <= 17;  // D3D10_SB_OPCODE_DP2, DP3, DP4
    uint32_t swapped = 0;                           // the slots exchanged with x in this instruction's sources
    for (const twattila::dxbc::Operand& source : sources) {
      const uint32_t first = source.select & 3;
      uint32_t slot = 1;
      while (source.mode == 1 && slot < 4 && ((source.select >> (2 * slot)) & 3) == first) ++slot;
      uint32_t select = 0;
      if (source.mode == 1 && slot < 4) {
        if (dot && ((swapped >> slot) & 1) != 0) continue;
        swapped |= 1u << slot;
        const uint32_t other = (source.select >> (2 * slot)) & 3;
        select = (source.select & ~(3u | (3u << (2 * slot)))) | other | (first << (2 * slot));
      } else {
        uint32_t defined = (source.type == TEMP) ? written[source.index[0]] : 0u;
        if (source.type == CONSTANT_BUFFER) defined = 0xF;  // memory: every component holds a value
        for (const twattila::dxbc::Operand& same : sources) {
          if (same.type != source.type || same.index != source.index) continue;
          for (uint32_t c = 0; c < (same.mode == 1 ? 4u : 1u); ++c) defined |= 1u << ((same.select >> (2 * c)) & 3);
        }
        defined &= ~(1u << first);
        if (defined == 0) continue;
        uint32_t other = (first + 1) & 3;  // the next defined one after it (z after y, as the old rotation where defined)
        while (((defined >> other) & 1) == 0) other = (other + 1) & 3;
        select = other * (source.mode == 1 ? 0x55u : 1u);
      }
      program.tokens[source.at] = (program.tokens[source.at] & ~(0xFFu << 4)) | (select << 4);
      changed = true;
    }
  }
  return changed ? twattila::dxbc::Write(code, program) : std::vector<uint8_t>{};
}

// Every float constant of the program's arithmetic (an immediate of add, div, dp2-4, eq, ge, lt, mad, min, max, mul,
// ne): its token, one mutant each.
inline std::vector<size_t> FloatConstants(const std::vector<uint32_t>& tokens) {
  constexpr std::array<uint32_t, 13> ARITHMETIC = {0, 14, 15, 16, 17, 24, 29, 49, 50, 51, 52, 56, 57};
  std::vector<size_t> list;
  for (const auto [at, length] : Instructions(tokens)) {
    if (std::find(ARITHMETIC.begin(), ARITHMETIC.end(), tokens[at] & 0x7FF) == ARITHMETIC.end()) continue;
    const size_t end = at + length;
    size_t next = twattila::dxbc::internal::FirstOperand(tokens, at);
    while (next < end) {
      twattila::dxbc::Operand operand;
      if (twattila::dxbc::ParseOperand(tokens, next, end, &operand) == 0) break;
      if (operand.type == twattila::dxbc::OPERAND_IMMEDIATE && (tokens[operand.at] >> 31) == 0) {
        const size_t count = ((tokens[operand.at] & 3) == 1) ? 1 : 4;
        for (size_t c = 0; c < count; ++c) {
          const float value = std::bit_cast<float>(tokens[operand.at + 1 + c]);
          if (std::isfinite(value) && std::abs(value) > 1e-30f) list.push_back(operand.at + 1 + c);
        }
      }
      next += operand.length;
    }
  }
  return list;
}

}  // namespace mutants
