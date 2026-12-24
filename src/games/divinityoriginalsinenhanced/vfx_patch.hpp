/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

#include "../twattila/dxbc.hpp"

// VFX Brightness in the game's own compiled effect shaders: their light times a row's gain, nothing else (opacity, height fog
// and the other targets stay), and the few clamps at 1 that cut an effect's light opened.
namespace divinity::vfx_patch {

namespace dxbc = twattila::dxbc;

// No pixel shader of the game's packs declares b2 to b10 (b10 is the add-on's).
constexpr uint32_t CONSTANTS_SLOT = 9;
struct Constants {
  float gain = 1.f;
  float limit = 1.f;  // an opened clamp's: 1 the game's
  std::array<float, 2> unused = {};
};

// The clamps that cut an effect's light at 1 where nothing after it needs a value under 1: the shader's saturating
// instruction, counted from its first one.
struct OpenedClamp {
  uint32_t hash = 0;
  uint32_t instruction = 0;
};
constexpr std::array<OpenedClamp, 9> OPENED_CLAMPS = {{
    {.hash = 0xC03379EC, .instruction = 45},  // a blood ripple's light
    {.hash = 0xEAE2E916, .instruction = 64},  // the glow in an earthquake's cracks
    {.hash = 0xF47883B9, .instruction = 2},   // a dust tornado
    {.hash = 0x08513723, .instruction = 21},  // a vine
    {.hash = 0x89832272, .instruction = 68},  // a water ward's reflection
    {.hash = 0x54DFFE7D, .instruction = 40},  // a frost shard's rim
    {.hash = 0x954312FC, .instruction = 49},  // a frozen body's rim
    {.hash = 0x1AA07D08, .instruction = 37},  // a plane of fog
    {.hash = 0xC56A40DB, .instruction = 73},  // a water zombie's reflection
}};

// The god rays' last pass: scene + rays into o0.
constexpr uint32_t GOD_RAYS_PS = 0x940951FA;

namespace internal {

constexpr uint32_t OPERAND_TEMP = 0;
constexpr uint32_t OPERAND_OUTPUT = 2;
constexpr uint32_t OPERAND_CONSTANT_BUFFER = 8;
constexpr uint32_t SATURATE = 1u << 13;
constexpr uint32_t MASK_XYZ = 0b0111;

constexpr uint32_t TempMask(uint32_t mask) { return 0x00100002u | (mask << 4); }
constexpr uint32_t TEMP_XYZW = 0x00100E46;
constexpr uint32_t OUTPUT_XYZ = 0x00102072;
constexpr uint32_t OUTPUT_W = 0x00102082;
constexpr uint32_t TEMP_XYZX = 0x00100246;
constexpr uint32_t TEMP_W = 0x0010003A;
constexpr uint32_t CONSTANT_X = 0x00208006;  // cb[][].xxxx
constexpr uint32_t CONSTANT_Y = 0x00208556;  // cb[][].yyyy

struct Instruction {
  size_t at = 0;
  size_t length = 0;
  uint32_t opcode = 0;
  std::vector<dxbc::Operand> operands;
};

// Every instruction with its operands; empty: malformed.
inline std::vector<Instruction> ReadInstructions(const std::vector<uint32_t>& tokens, size_t first) {
  std::vector<Instruction> instructions;
  for (size_t at = first; at < tokens.size();) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    Instruction instruction = {.at = at, .length = length, .opcode = tokens[at] & 0x7FF};
    for (size_t operand_at = dxbc::internal::FirstOperand(tokens, at); operand_at < at + length;) {
      dxbc::Operand operand;
      if (dxbc::ParseOperand(tokens, operand_at, at + length, &operand) == 0) return {};
      operand_at += operand.length;
      instruction.operands.push_back(operand);
    }
    instructions.push_back(std::move(instruction));
    at += length;
  }
  return instructions;
}

// Where an effect takes the height fog's colour (cb13[4 to 6].y, moved into a register first) off its own light: that light's
// operand there (one factor of it in a `mad`), null in a shader without height fog. False: it has the fog, and no light of its
// own there (pure fog: nothing to brighten).
inline bool LightBeforeFog(const std::vector<Instruction>& instructions, const dxbc::Operand** light, size_t* index) {
  constexpr size_t REACH = 14;
  for (size_t fog = 0; fog < instructions.size(); ++fog) {
    const auto& move = instructions[fog];
    if (move.opcode != dxbc::OP_MOV || move.operands.size() != 2) continue;
    const auto& source = move.operands[1];
    if (source.type != OPERAND_CONSTANT_BUFFER || source.index != std::array<uint32_t, 2>{13, 4} || source.mode != 2 || source.select != 1) continue;
    const auto is_fog = [fog_register = move.operands[0].index[0]](const dxbc::Operand& operand) {
      return operand.type == OPERAND_TEMP && operand.negated && operand.index[0] == fog_register;
    };
    for (size_t at = fog + 1; at < std::min(fog + REACH, instructions.size()); ++at) {
      const auto& [start, length, opcode, operands] = instructions[at];
      if (opcode != dxbc::OP_ADD && opcode != dxbc::OP_MAD) continue;
      // `add light, -fog` and `mad a, b, -fog`; `add -fog, light` where the light is an input, a constant or a number.
      if (is_fog(operands.back())) {
        *light = &operands[operands.size() - 2];
      } else if (opcode == dxbc::OP_ADD && is_fog(operands[1])) {
        *light = &operands[2];
      } else {
        continue;
      }
      *index = at;
      return true;
    }
    return false;
  }
  return true;
}

}  // namespace internal

// `code` (an effect's pixel shader, its hash `hash`) with its light times b9[0].x and its opened clamp at b9[0].y. The light:
// before the height fog where the shader takes fog off it, the rays alone in the god rays' last pass, else its first target
// (an additive effect's, a light shaft's, the G-buffer's emissive one). Empty: not as expected.
inline std::vector<uint8_t> Patch(std::span<const uint8_t> code, uint32_t hash) {
  using namespace internal;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  size_t temps_at = 0;
  const size_t first = dxbc::internal::FirstInstruction(tokens, &temps_at);
  if (first == 0) return {};
  const std::vector<Instruction> instructions = ReadInstructions(tokens, first);
  if (instructions.empty()) return {};

  size_t gain_index = 0;
  const dxbc::Operand* light = nullptr;
  if (hash != GOD_RAYS_PS) {
    if (!LightBeforeFog(instructions, &light, &gain_index)) return {};
  } else {
    const auto sum = std::ranges::find_if(instructions, [](const Instruction& instruction) {
      return instruction.opcode == dxbc::OP_ADD && instruction.operands[0].type == OPERAND_OUTPUT;
    });
    if (sum == instructions.end()) return {};
    gain_index = static_cast<size_t>(sum - instructions.begin());
    light = &sum->operands[1];
  }
  const auto clamp = std::ranges::find(OPENED_CLAMPS, hash, &OpenedClamp::hash);
  // The light with the gain, or the first target before it. Three shaders have no register of their own (temps_at 0).
  const uint32_t new_temp = (temps_at != 0) ? tokens[temps_at] : 0u;

  std::vector<uint32_t> patched(tokens.begin(), tokens.begin() + static_cast<std::ptrdiff_t>(first));
  bool wrote_output = false;
  for (size_t index = 0; index < instructions.size(); ++index) {
    const auto& instruction = instructions[index];
    const auto copy = [&](size_t start, size_t end) {
      patched.insert(patched.end(), tokens.begin() + static_cast<std::ptrdiff_t>(start), tokens.begin() + static_cast<std::ptrdiff_t>(end));
    };
    if (light != nullptr && index == gain_index) {
      // The light times the gain in the lanes the instruction writes, then the instruction with that in its place.
      patched.insert(patched.end(), {dxbc::OP_MUL | (static_cast<uint32_t>(6 + light->length) << 24),
                                     TempMask(instruction.operands[0].select & 0xF), new_temp});
      copy(light->at, light->at + light->length);
      patched.insert(patched.end(), {CONSTANT_X, CONSTANTS_SLOT, 0u});
      const size_t start = patched.size();
      copy(instruction.at, light->at);
      patched.insert(patched.end(), {TEMP_XYZW, new_temp});
      copy(light->at + light->length, instruction.at + instruction.length);
      patched[start] = (patched[start] & ~(0x7Fu << 24)) | (static_cast<uint32_t>(patched.size() - start) << 24);
      continue;
    }
    if (light == nullptr && instruction.opcode == dxbc::OP_RETC) return {};
    if (light == nullptr && instruction.opcode == dxbc::OP_RET) {
      patched.insert(patched.end(), {dxbc::OP_MUL | (8u << 24), OUTPUT_XYZ, 0u, TEMP_XYZX, new_temp, CONSTANT_X, CONSTANTS_SLOT, 0u,
                                     dxbc::OP_MOV | (5u << 24), OUTPUT_W, 0u, TEMP_W, new_temp});
    }
    const size_t copied = patched.size();
    copy(instruction.at, instruction.at + instruction.length);
    if (instruction.operands.empty()) continue;
    const dxbc::Operand& destination = instruction.operands[0];
    const size_t destination_at = copied + (destination.at - instruction.at);
    if (light == nullptr && destination.type == OPERAND_OUTPUT && destination.index[0] == 0) {
      patched[destination_at] = TempMask(destination.select & 0xF);
      patched[destination_at + 1] = new_temp;
      wrote_output = true;
    }
    if (clamp != OPENED_CLAMPS.end() && index == clamp->instruction) {
      if ((patched[copied] & SATURATE) == 0 || (destination.select & 0xF) != MASK_XYZ) return {};
      patched[copied] &= ~SATURATE;
      const uint32_t target = patched[destination_at + 1];
      patched.insert(patched.end(), {dxbc::OP_MAX | (7u << 24), TempMask(MASK_XYZ), target, TEMP_XYZX, target, dxbc::IMMEDIATE_SCALAR, 0u,
                                     dxbc::OP_MIN | (8u << 24), TempMask(MASK_XYZ), target, TEMP_XYZX, target, CONSTANT_Y, CONSTANTS_SLOT, 0u});
    }
  }
  if (light == nullptr && !wrote_output) return {};
  if (temps_at != 0) {
    ++patched[temps_at];
  } else {
    patched.insert(patched.begin() + static_cast<std::ptrdiff_t>(first), {dxbc::OP_DCL_TEMPS | (2u << 24), 1u});
    temps_at = first + 1;
  }
  const auto declaration = dxbc::ConstantBufferDeclaration(CONSTANTS_SLOT, 1);
  patched.insert(patched.begin() + static_cast<std::ptrdiff_t>(temps_at - 1), declaration.begin(), declaration.end());
  patched[1] = static_cast<uint32_t>(patched.size());
  tokens = std::move(patched);
  return dxbc::Write(code, program);
}

}  // namespace divinity::vfx_patch
