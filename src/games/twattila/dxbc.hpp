/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// DXBC (Shader Model 4 / 5 bytecode) for the shaders the addon patches as the game creates them
// (screen_space_shadows.hpp's sun light, grass_fade.hpp's grass): the program's tokens out and back in; the
// signatures' elements (ray tracing's scene shaders, rt_core.hpp); the resource definitions' names (rt_material.hpp); the
// in-draw object motion's targets
// (object_motion.hpp); WH3's velocity (twwarhammer3/object_motion.hpp).
namespace twattila::dxbc {

// The opcodes the shader patches use, by Microsoft's names (D3D12TokenizedProgramFormat.hpp: D3D10_SB_OPCODE_<name> and
// D3D11_SB_OPCODE_<name>, checked by test/tw_dxbc_tokens). Own lists, unchecked, remain in screen_space_shadows.hpp,
// water_effects.hpp, rt_core.hpp, twpharaohdynasties/fog_strength.hpp, twwarhammer/grass_height.hpp,
// twwarhammer3/vfx_particles.hpp and twtroy/vfx_brightness.hpp: each goes with that
// file's next change.
constexpr uint32_t OP_ADD = 0;
constexpr uint32_t OP_AND = 1;
constexpr uint32_t OP_BREAK = 2;
constexpr uint32_t OP_BREAKC = 3;
constexpr uint32_t OP_CALL = 4;
constexpr uint32_t OP_CALLC = 5;
constexpr uint32_t OP_CASE = 6;
constexpr uint32_t OP_CONTINUE = 7;
constexpr uint32_t OP_CONTINUEC = 8;
constexpr uint32_t OP_DERIV_RTX = 11;
constexpr uint32_t OP_DERIV_RTY = 12;
constexpr uint32_t OP_DISCARD = 13;
constexpr uint32_t OP_DIV = 14;
constexpr uint32_t OP_DP2 = 15;
constexpr uint32_t OP_DP3 = 16;
constexpr uint32_t OP_DP4 = 17;
constexpr uint32_t OP_ELSE = 18;
constexpr uint32_t OP_ENDIF = 21;
constexpr uint32_t OP_ENDLOOP = 22;
constexpr uint32_t OP_ENDSWITCH = 23;
constexpr uint32_t OP_EQ = 24;
constexpr uint32_t OP_FRC = 26;
constexpr uint32_t OP_FTOI = 27;
constexpr uint32_t OP_FTOU = 28;
constexpr uint32_t OP_GE = 29;
constexpr uint32_t OP_IADD = 30;
constexpr uint32_t OP_IF = 31;
constexpr uint32_t OP_IEQ = 32;
constexpr uint32_t OP_IMAD = 35;
constexpr uint32_t OP_IMUL = 38;
constexpr uint32_t OP_INE = 39;
constexpr uint32_t OP_ISHL = 41;
constexpr uint32_t OP_ITOF = 43;
constexpr uint32_t OP_LABEL = 44;
constexpr uint32_t OP_LD = 45;
constexpr uint32_t OP_LD_MS = 46;
constexpr uint32_t OP_LOOP = 48;
constexpr uint32_t OP_LT = 49;
constexpr uint32_t OP_MAD = 50;
constexpr uint32_t OP_MIN = 51;
constexpr uint32_t OP_MAX = 52;
constexpr uint32_t OP_CUSTOMDATA = 53;
constexpr uint32_t OP_MOV = 54;
constexpr uint32_t OP_MOVC = 55;
constexpr uint32_t OP_MUL = 56;
constexpr uint32_t OP_NE = 57;
constexpr uint32_t OP_NOT = 59;
constexpr uint32_t OP_OR = 60;
constexpr uint32_t OP_RESINFO = 61;
constexpr uint32_t OP_RET = 62;
constexpr uint32_t OP_RETC = 63;
constexpr uint32_t OP_ROUND_NE = 64;
constexpr uint32_t OP_ROUND_NI = 65;
constexpr uint32_t OP_RSQ = 68;
constexpr uint32_t OP_SAMPLE = 69;
constexpr uint32_t OP_SAMPLE_C = 70;
constexpr uint32_t OP_SAMPLE_C_LZ = 71;
constexpr uint32_t OP_SAMPLE_L = 72;
constexpr uint32_t OP_SAMPLE_D = 73;
constexpr uint32_t OP_SAMPLE_B = 74;
constexpr uint32_t OP_SWITCH = 76;
constexpr uint32_t OP_SINCOS = 77;
constexpr uint32_t OP_UDIV = 78;
constexpr uint32_t OP_UMUL = 81;
constexpr uint32_t OP_UTOF = 86;
constexpr uint32_t OP_DCL_RESOURCE = 88;
constexpr uint32_t OP_DCL_CONSTANT_BUFFER = 89;
constexpr uint32_t OP_DCL_SAMPLER = 90;
constexpr uint32_t OP_DCL_GS_OUTPUT_PRIMITIVE_TOPOLOGY = 92;
constexpr uint32_t OP_DCL_GS_INPUT_PRIMITIVE = 93;
constexpr uint32_t OP_DCL_MAX_OUTPUT_VERTEX_COUNT = 94;
constexpr uint32_t OP_DCL_INPUT = 95;
constexpr uint32_t OP_DCL_INPUT_SGV = 96;
constexpr uint32_t OP_DCL_INPUT_SIV = 97;
constexpr uint32_t OP_DCL_INPUT_PS = 98;
constexpr uint32_t OP_DCL_INPUT_PS_SGV = 99;
constexpr uint32_t OP_DCL_INPUT_PS_SIV = 100;
constexpr uint32_t OP_DCL_OUTPUT = 101;
constexpr uint32_t OP_DCL_OUTPUT_SIV = 103;
constexpr uint32_t OP_DCL_TEMPS = 104;
constexpr uint32_t OP_DCL_INDEXABLE_TEMP = 105;
constexpr uint32_t OP_DCL_GLOBAL_FLAGS = 106;
constexpr uint32_t OP_GATHER4 = 109;
constexpr uint32_t OP_EMIT_STREAM = 117;
constexpr uint32_t OP_GATHER4_C = 126;
constexpr uint32_t OP_GATHER4_PO = 127;
constexpr uint32_t OP_GATHER4_PO_C = 128;
constexpr uint32_t OP_DERIV_RTX_COARSE = 122;
constexpr uint32_t OP_DERIV_RTY_COARSE = 124;
constexpr uint32_t OP_RCP = 129;
constexpr uint32_t OP_UADDC = 132;
constexpr uint32_t OP_USUBB = 133;
constexpr uint32_t OP_SWAPC = 142;
constexpr uint32_t OP_DCL_STREAM = 143;
constexpr uint32_t OP_DCL_FUNCTION_BODY = 144;
constexpr uint32_t OP_LD_RAW = 165;
// The in-draw motion's targets (AddMotionTargets): the motion in render pixels, the surface's depth.
constexpr uint32_t MOTION_TARGET = 6;
constexpr uint32_t MOTION_DEPTH_TARGET = 7;
// With the surface (`surface` below): the drawn triangle's own normal, 0: none [NV: RTXDI FullSample RasterizedGBuffer.hlsl:208 o_geoNormal],
// and beside target 7's word the view depth [NV: the same, :119 and :204 o_viewDepth]. A shader writes the word, the view depth and the normal
// together or none of them.
constexpr uint32_t FACE_TARGET = 5;
// The rows a normal is made from, the pixel stage's: register k = (A, B, C) of the place's part k = dot(register.xyz, (SV_Position.xy, 1)) x the view
// depth, from the eye, with this frame's jitter. Unbound: every normal 0.
constexpr uint32_t FACE_ROWS_SLOT = 11;
// Target 5's values that are no normal (a packed one's halves end at 0xFFFE): `face_mark` below, by the game's shader; a reader takes no normal from
// FACE_MARKS up.
constexpr uint32_t FACE_MARKS = 0xFFFF0000u;
constexpr uint32_t FACE_FAR_TREE = 0xFFFFFFFFu;      // a far tree's card, turned to the camera
constexpr uint32_t FACE_FLAT_SOLDIER = 0xFFFFFFFEu;  // a flat soldier's
// Target 7's word of a draw without a motion of its own: its depth's bits with the top two set (-2 or less; a depth of 1: 0, not drawn).
constexpr uint32_t STANDING_WORD = 0xC0000000u;
// `plant` below: a plant's shader hands its view depth out below 0, the mark by which a pass tells it from solid matter [NV: RTXPT marks two-sided foliage
// in the material, isTwoSidedFoliageMaterial, for the one-sided face rule; target 7 has no bit left, a view depth is above 0].

// dcl_constantbuffer cb<slot>[<registers>], immediateIndexed.
constexpr std::array<uint32_t, 4> ConstantBufferDeclaration(uint32_t slot, uint32_t registers) {
  return {OP_DCL_CONSTANT_BUFFER | (4u << 24), 0x00208E46u, slot, registers};
}

// Its checksum: MD5's rounds over everything after the checksum with DXBC's own padding (the bit count first in the
// last block, (bits >> 2) | 1 last).
inline std::array<uint32_t, 4> Checksum(std::span<const uint8_t> code) {
  static constexpr std::array<uint32_t, 64> SHIFTS = {
      7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
      5, 9, 14, 20, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21,
      6, 10, 15, 21, 6, 10, 15, 21};
  static constexpr std::array<uint32_t, 64> SINES = {
      0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
      0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
      0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
      0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
      0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
      0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
      0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
      0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
  std::array<uint32_t, 4> state = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
  const auto rounds = [&](const uint8_t* block) {
    std::array<uint32_t, 16> words;
    std::memcpy(words.data(), block, 64);
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    for (uint32_t i = 0; i < 64; ++i) {
      uint32_t f = 0;
      uint32_t g = 0;
      if (i < 16) {
        f = (b & c) | (~b & d);
        g = i;
      } else if (i < 32) {
        f = (d & b) | (~d & c);
        g = (5 * i + 1) % 16;
      } else if (i < 48) {
        f = b ^ c ^ d;
        g = (3 * i + 5) % 16;
      } else {
        f = c ^ (b | ~d);
        g = (7 * i) % 16;
      }
      f += a + SINES[i] + words[g];
      a = d;
      d = c;
      c = b;
      b += (f << SHIFTS[i]) | (f >> (32 - SHIFTS[i]));
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
  };
  const std::span<const uint8_t> body = code.subspan(20);
  const auto bits = static_cast<uint32_t>(body.size() * 8);
  const uint32_t bits_part2 = (bits >> 2) | 1u;
  const size_t full = body.size() / 64 * 64;
  for (size_t at = 0; at < full; at += 64) rounds(body.data() + at);
  const size_t left = body.size() - full;
  std::array<uint8_t, 64> block = {};
  if (left < 56) {
    std::memcpy(block.data(), &bits, 4);
    std::memcpy(block.data() + 4, body.data() + full, left);
    block[4 + left] = 0x80;
    std::memcpy(block.data() + 60, &bits_part2, 4);
    rounds(block.data());
  } else {
    std::memcpy(block.data(), body.data() + full, left);
    block[left] = 0x80;
    rounds(block.data());
    block = {};
    std::memcpy(block.data(), &bits, 4);
    std::memcpy(block.data() + 60, &bits_part2, 4);
    rounds(block.data());
  }
  return state;
}

// A shader's program chunk (SHDR / SHEX) as tokens, and where it sits in the container.
struct Program {
  std::vector<uint32_t> tokens;   // empty: not DXBC, or malformed
  std::vector<uint32_t> offsets;  // the container's chunks
  size_t chunk = 0;               // the program's
};

// A container's chunks, each whole; empty: not DXBC, or malformed.
inline std::vector<uint32_t> ReadChunks(std::span<const uint8_t> code) {
  const auto read = [&](size_t at) {
    uint32_t value = 0;
    std::memcpy(&value, code.data() + at, 4);
    return value;
  };
  if (code.size() < 32 || std::memcmp(code.data(), "DXBC", 4) != 0 || read(24) != code.size()) return {};
  // Each size against what is left, never as a sum (a malformed one would wrap it, 32-bit's size_t too).
  const uint32_t chunk_count = read(28);
  if (chunk_count > (code.size() - 32) / 4) return {};
  std::vector<uint32_t> offsets(chunk_count);
  for (uint32_t index = 0; index < chunk_count; ++index) {
    offsets[index] = read(32 + 4 * size_t{index});
    // Every chunk whole, not the program's alone: ReadElements and ReplaceChunks read the others by their sizes.
    if (offsets[index] > code.size() - 8 || read(size_t{offsets[index]} + 4) > code.size() - 8 - offsets[index]) return {};
  }
  return offsets;
}

inline Program Read(std::span<const uint8_t> code) {
  Program program = {.offsets = ReadChunks(code)};
  program.chunk = program.offsets.size();
  for (size_t index = 0; index < program.offsets.size(); ++index) {
    if (std::memcmp(code.data() + program.offsets[index], "SHDR", 4) == 0
        || std::memcmp(code.data() + program.offsets[index], "SHEX", 4) == 0) {
      program.chunk = index;
    }
  }
  if (program.chunk == program.offsets.size()) return {};
  uint32_t size = 0;
  std::memcpy(&size, code.data() + program.offsets[program.chunk] + 4, 4);
  if (size % 4 != 0) return {};
  program.tokens.resize(size / 4);
  std::memcpy(program.tokens.data(), code.data() + program.offsets[program.chunk] + 8, size);
  if (program.tokens.size() < 2 || program.tokens[1] != program.tokens.size()) return {};
  return program;
}

// A shader's resource definitions (its RDEF chunk): which slot each texture, sampler and constant buffer name is bound to,
// and each constant's place. No constant's type is read.
struct Reflection {
  // D3D_SHADER_INPUT_TYPE, D3D_SHADER_VARIABLE_FLAGS.
  static constexpr uint32_t KIND_CONSTANT_BUFFER = 0;
  static constexpr uint32_t KIND_TEXTURE = 2;
  static constexpr uint32_t VARIABLE_USED = 2;

  struct Binding {
    std::string_view name;
    uint32_t kind = 0;
    uint32_t dimension = 0;  // D3D_SRV_DIMENSION
    uint32_t slot = 0;
    uint32_t count = 0;
  };
  struct Variable {
    std::string_view name;
    uint32_t buffer = 0;  // buffers' index
    uint32_t offset = 0;
    uint32_t size = 0;
    bool used = false;
  };
  struct ConstantBuffer {
    std::string_view name;
    uint32_t size = 0;
  };
  // The names point into the shader's code: they live as long as it does.
  std::vector<Binding> bindings;
  std::vector<ConstantBuffer> buffers;
  std::vector<Variable> variables;

  [[nodiscard]] const Binding* FindBinding(std::string_view name, uint32_t kind) const {
    const auto found = std::ranges::find_if(bindings, [&](const Binding& binding) { return binding.kind == kind && binding.name == name; });
    return (found != bindings.end() ? &*found : nullptr);
  }
};

// `code`'s definitions; none: not DXBC, no RDEF (a stripped shader), or malformed. The layout is d3d11shader.h's structures
// as fxc writes them: a header of 28 bytes (Shader Model 5.0's goes on with "RD11"), bindings of 32, constant buffers of
// 24, constants of 24 (Shader Model 5.0: 40). Every offset counts from the chunk's data and is checked.
inline std::optional<Reflection> ReadReflection(std::span<const uint8_t> code) {
  const auto read = [](std::span<const uint8_t> data, size_t at) {
    uint32_t value = 0;
    std::memcpy(&value, data.data() + at, 4);
    return value;
  };
  std::span<const uint8_t> data;
  for (const uint32_t offset : ReadChunks(code)) {
    if (std::memcmp(code.data() + offset, "RDEF", 4) == 0) data = code.subspan(size_t{offset} + 8, read(code, size_t{offset} + 4));
  }
  if (data.size() < 28) return {};
  // `count` rows of `size` bytes at `offset`, all inside the chunk.
  const auto fits = [&](uint32_t offset, uint32_t count, uint32_t size) {
    return offset <= data.size() && count <= (data.size() - offset) / size;
  };
  bool names_whole = true;
  const auto name_at = [&](uint32_t offset) -> std::string_view {
    if (offset < data.size()) {
      const auto* text = reinterpret_cast<const char*>(data.data() + offset);
      const size_t length = strnlen(text, data.size() - offset);
      if (length < data.size() - offset) return {text, length};
    }
    names_whole = false;
    return {};
  };
  const uint32_t buffer_count = read(data, 0);
  const uint32_t buffer_offset = read(data, 4);
  const uint32_t binding_count = read(data, 8);
  const uint32_t binding_offset = read(data, 12);
  // Shader Model 5.1 has other rows; D3D11 has none of it.
  const uint32_t version = read(data, 16) & 0xFFFF;
  if (version > 0x0500 || !fits(buffer_offset, buffer_count, 24) || !fits(binding_offset, binding_count, 32)) return {};
  const uint32_t variable_size = (version == 0x0500 ? 40 : 24);
  Reflection reflection;
  for (uint32_t index = 0; index < binding_count; ++index) {
    const size_t at = binding_offset + (32 * size_t{index});
    reflection.bindings.push_back({
        .name = name_at(read(data, at)),
        .kind = read(data, at + 4),
        .dimension = read(data, at + 12),
        .slot = read(data, at + 20),
        .count = read(data, at + 24),
    });
  }
  for (uint32_t index = 0; index < buffer_count; ++index) {
    const size_t at = buffer_offset + (24 * size_t{index});
    const uint32_t variable_count = read(data, at + 4);
    const uint32_t variable_offset = read(data, at + 8);
    if (!fits(variable_offset, variable_count, variable_size)) return {};
    reflection.buffers.push_back({.name = name_at(read(data, at)), .size = read(data, at + 12)});
    for (uint32_t variable = 0; variable < variable_count; ++variable) {
      const size_t row = variable_offset + (variable_size * size_t{variable});
      reflection.variables.push_back({
          .name = name_at(read(data, row)),
          .buffer = index,
          .offset = read(data, row + 4),
          .size = read(data, row + 8),
          .used = (read(data, row + 12) & Reflection::VARIABLE_USED) != 0,
      });
    }
  }
  if (!names_whole) return {};
  return reflection;
}

// An instruction's (or declaration's) length in tokens at `at`; 0: malformed.
inline size_t Length(const std::vector<uint32_t>& tokens, size_t at) {
  const bool custom_data = (tokens[at] & 0x7FF) == OP_CUSTOMDATA;
  if (custom_data && at + 1 >= tokens.size()) return 0;
  const size_t length = (custom_data ? tokens[at + 1] : ((tokens[at] >> 24) & 0x7F));
  return (length > tokens.size() - at ? 0 : length);
}

// An operand of an instruction: its type (D3D10_SB_OPERAND_TYPE), its component mode and selection, modifier, its
// indices (immediate; `relative` when not) or an immediate's values.
constexpr uint32_t OPERAND_IMMEDIATE = 4;
// A one-component immediate's token (its value follows).
constexpr uint32_t IMMEDIATE_SCALAR = 1u | (OPERAND_IMMEDIATE << 12);
struct Operand {
  size_t at = 0;
  size_t length = 0;
  uint32_t type = 0;
  uint32_t mode = 0;    // 0 mask, 1 swizzle, 2 one component
  uint32_t select = 0;  // its mask, swizzle or component
  bool modified = false;
  bool negated = false;  // its modifier: negate only
  bool relative = false;
  std::array<uint32_t, 2> index = {};
  std::array<uint32_t, 4> values = {};  // an immediate's (a scalar's for every component)
};

// An operand at `at` (before `end`); its length 0: malformed.
inline size_t ParseOperand(const std::vector<uint32_t>& tokens, size_t at, size_t end, Operand* operand) {
  if (at >= end) return 0;
  const uint32_t token = tokens[at];
  size_t next = at + 1;
  operand->at = at;
  operand->type = (token >> 12) & 0xFF;
  operand->mode = (token >> 2) & 3;
  operand->select = (token >> 4) & 0xFF;
  if ((token >> 31) != 0) {
    uint32_t extended = 0;
    do {
      if (next >= end) return 0;
      extended = tokens[next++];
      // A modifier (type 1) other than none.
      if ((extended & 0x3F) == 1 && ((extended >> 6) & 0xFF) != 0) operand->modified = true;
      if ((extended & 0x3F) == 1 && ((extended >> 6) & 0xFF) == 1) operand->negated = true;
    } while ((extended >> 31) != 0);
  }
  if (operand->type == OPERAND_IMMEDIATE) {
    const size_t count = ((token & 3) == 1) ? 1 : 4;
    if (next + count > end) return 0;
    for (size_t component = 0; component < 4; ++component) operand->values[component] = tokens[next + (count == 1 ? 0 : component)];
    next += count;
  }
  const uint32_t dimensions = (token >> 20) & 3;
  for (uint32_t dimension = 0; dimension < dimensions; ++dimension) {
    const uint32_t representation = (token >> (22 + 3 * dimension)) & 7;
    if (representation == 0 || representation == 3) {
      if (next >= end) return 0;
      if (dimension < 2) operand->index[dimension] = tokens[next];
      ++next;
    } else if (representation == 1 || representation == 4) {
      next += 2;
    }
    if (representation >= 2) {
      operand->relative = true;
      Operand nested;
      const size_t nested_length = ParseOperand(tokens, next, end, &nested);
      if (nested_length == 0) return 0;
      next += nested_length;
    }
  }
  if (next > end) return 0;
  operand->length = next - at;
  return operand->length;
}

// `code` with `program`'s tokens (grown, their count in the second) as its program: every chunk after it moved, the
// size and the checksum again.
inline std::vector<uint8_t> Write(std::span<const uint8_t> code, const Program& program) {
  uint32_t old_size;
  std::memcpy(&old_size, code.data() + program.offsets[program.chunk] + 4, 4);
  const auto new_size = static_cast<uint32_t>(program.tokens.size() * 4);
  const uint32_t growth = new_size - old_size;  // wraps when the program shrinks: unsigned sums below wrap back
  std::vector<uint8_t> patched(static_cast<size_t>(static_cast<uint32_t>(code.size()) + growth));
  const uint32_t program_start = program.offsets[program.chunk] + 8;
  const uint32_t program_end = program_start + old_size;
  std::memcpy(patched.data(), code.data(), program_start);
  std::memcpy(patched.data() + program_start, program.tokens.data(), new_size);
  std::memcpy(patched.data() + static_cast<uint32_t>(program_end + growth), code.data() + program_end, code.size() - program_end);
  const auto write = [&](size_t at, uint32_t value) { std::memcpy(patched.data() + at, &value, 4); };
  write(program_start - 4, new_size);
  write(24, static_cast<uint32_t>(patched.size()));
  for (size_t index = 0; index < program.offsets.size(); ++index) {
    if (program.offsets[index] > program.offsets[program.chunk]) write(32 + 4 * index, program.offsets[index] + growth);
  }
  const auto checksum = Checksum(patched);
  std::memcpy(patched.data() + 4, checksum.data(), 16);
  return patched;
}

// A signature chunk's (`tag`: ISGN / OSGN) element: its semantic name and index, its component type
// (D3D_REGISTER_COMPONENT_TYPE), its system value (D3D_NAME) and components.
struct SignatureElement {
  std::string_view name;
  uint32_t index = 0;
  uint32_t component_type = 0;
  uint32_t system_value = 0;
  uint8_t mask = 0;
};

// The first element of `program`'s chunk `tag` that `matches` (the element, its register) into `found`; false: none.
inline bool FindSignatureElement(std::span<const uint8_t> code, const Program& program, const char (&tag)[5], const auto& matches,
                                 SignatureElement* found) {
  const auto read = [&](size_t at) {
    uint32_t value = 0;
    if (at + 4 <= code.size()) std::memcpy(&value, code.data() + at, 4);
    return value;
  };
  for (const uint32_t offset : program.offsets) {
    if (std::memcmp(code.data() + offset, tag, 4) != 0) continue;
    const size_t data = offset + 8;
    const uint32_t count = read(data);
    for (uint32_t element = 0; element < count; ++element) {
      const size_t at = data + 8 + (24 * size_t{element});
      const size_t name = data + read(at);
      if (at + 24 > code.size() || name >= code.size()) return false;
      const SignatureElement candidate = {
          .name = std::string_view(reinterpret_cast<const char*>(code.data() + name),
                                   strnlen(reinterpret_cast<const char*>(code.data() + name), code.size() - name)),
          .index = read(at + 4),
          .component_type = read(at + 12),
          .system_value = read(at + 8),
          .mask = code[at + 20],
      };
      if (matches(candidate, read(at + 16))) {
        *found = candidate;
        return true;
      }
    }
  }
  return false;
}

namespace internal {

// A signature chunk's element, to read and write the chunk whole.
struct Element {
  std::string name;
  uint32_t index = 0;
  uint32_t system_value = 0;
  uint32_t component_type = 0;
  uint32_t reg = 0;
  uint8_t mask = 0;
  uint8_t rw_mask = 0;  // inputs: the components always read; outputs: never written
};

inline size_t FindChunk(std::span<const uint8_t> code, const Program& program, const char (&tag)[5]) {
  const auto found = std::ranges::find_if(program.offsets, [&](uint32_t offset) { return std::memcmp(code.data() + offset, tag, 4) == 0; });
  return static_cast<size_t>(found - program.offsets.begin());
}

// A signature chunk: the count and 8, the elements (24 bytes each; `streams`: OSG5's, 28, each behind its stream's number), their names.
inline bool ReadElements(std::span<const uint8_t> code, const Program& program, size_t chunk, std::vector<Element>* elements, bool streams = false) {
  const auto read = [&](size_t at) {
    uint32_t value = 0;
    std::memcpy(&value, code.data() + at, 4);
    return value;
  };
  const size_t data = program.offsets[chunk] + 8;
  const size_t size = read(program.offsets[chunk] + 4);  // inside `code` (Read)
  if (size < 8) return false;
  const size_t stream_bytes = (streams ? 4 : 0);
  const uint32_t count = read(data);
  if (count > (size - 8) / (24 + stream_bytes)) return false;
  for (uint32_t element = 0; element < count; ++element) {
    const size_t at = data + 8 + ((24 + stream_bytes) * size_t{element}) + stream_bytes;
    const size_t name = read(at);
    if (name >= size) return false;
    const char* text = reinterpret_cast<const char*>(code.data() + data + name);
    elements->push_back({
        .name = std::string(text, strnlen(text, size - name)),
        .index = read(at + 4),
        .system_value = read(at + 8),
        .component_type = read(at + 12),
        .reg = read(at + 16),
        .mask = code[at + 20],
        .rw_mask = code[at + 21],
    });
  }
  return true;
}

inline std::vector<uint8_t> WriteElements(const std::vector<Element>& elements, bool streams = false) {
  const size_t stream_bytes = (streams ? 4 : 0);  // stream 0
  std::vector<uint8_t> data(8 + ((24 + stream_bytes) * elements.size()));
  const auto put = [&](size_t at, uint32_t value) { std::memcpy(data.data() + at, &value, 4); };
  put(0, static_cast<uint32_t>(elements.size()));
  put(4, 8);
  std::vector<std::pair<std::string_view, uint32_t>> names;
  for (size_t element = 0; element < elements.size(); ++element) {
    const Element& written = elements[element];
    auto name = std::ranges::find(names, std::string_view(written.name), &std::pair<std::string_view, uint32_t>::first);
    if (name == names.end()) {
      name = names.insert(names.end(), {written.name, static_cast<uint32_t>(data.size())});
      data.insert(data.end(), written.name.begin(), written.name.end());
      data.push_back(0);
    }
    const size_t at = 8 + ((24 + stream_bytes) * element) + stream_bytes;
    put(at, name->second);
    put(at + 4, written.index);
    put(at + 8, written.system_value);
    put(at + 12, written.component_type);
    put(at + 16, written.reg);
    data[at + 20] = written.mask;
    data[at + 21] = written.rw_mask;
  }
  while (data.size() % 4 != 0) data.push_back(0xAB);
  return data;
}

// A chunk of a container: its tag and its bytes.
struct Chunk {
  std::string_view tag;
  std::span<const uint8_t> data;
};

inline std::vector<uint8_t> WriteContainer(std::span<const Chunk> chunks) {
  constexpr uint32_t CONTAINER_VERSION = 1;
  size_t size = 32 + 4 * chunks.size();
  for (const Chunk& chunk : chunks) size += 8 + chunk.data.size();
  std::vector<uint8_t> container(size);
  const auto write = [&](size_t at, uint32_t value) { std::memcpy(container.data() + at, &value, 4); };
  std::memcpy(container.data(), "DXBC", 4);
  write(20, CONTAINER_VERSION);
  write(24, static_cast<uint32_t>(size));
  write(28, static_cast<uint32_t>(chunks.size()));
  size_t at = 32 + 4 * chunks.size();
  for (size_t index = 0; index < chunks.size(); ++index) {
    write(32 + 4 * index, static_cast<uint32_t>(at));
    std::memcpy(container.data() + at, chunks[index].tag.data(), 4);
    write(at + 4, static_cast<uint32_t>(chunks[index].data.size()));
    std::ranges::copy(chunks[index].data, container.begin() + static_cast<std::ptrdiff_t>(at + 8));
    at += 8 + chunks[index].data.size();
  }
  const auto checksum = Checksum(container);
  std::memcpy(container.data() + 4, checksum.data(), 16);
  return container;
}

// The container again with `program`'s tokens and both signatures replaced, the rest as they were.
inline std::vector<uint8_t> ReplaceChunks(std::span<const uint8_t> code, const Program& program, size_t input_chunk, size_t output_chunk,
                                          const std::vector<Element>& inputs, const std::vector<Element>& outputs) {
  const std::vector<uint8_t> input_data = WriteElements(inputs);
  const std::vector<uint8_t> output_data = WriteElements(outputs);
  const std::span<const uint8_t> program_data(reinterpret_cast<const uint8_t*>(program.tokens.data()), program.tokens.size() * 4);
  std::vector<Chunk> chunks;
  for (size_t index = 0; index < program.offsets.size(); ++index) {
    const size_t offset = program.offsets[index];
    uint32_t size = 0;
    std::memcpy(&size, code.data() + offset + 4, 4);
    Chunk chunk = {.tag = std::string_view(reinterpret_cast<const char*>(code.data() + offset), 4), .data = code.subspan(offset + 8, size)};
    if (index == input_chunk) {
      chunk.data = input_data;
    } else if (index == output_chunk) {
      chunk.data = output_data;
    } else if (index == program.chunk) {
      chunk.data = program_data;
    }
    chunks.push_back(chunk);
  }
  return WriteContainer(chunks);
}

// Whether an element has this semantic name, in any case.
inline bool Named(const Element& element, std::string_view lower_case) {
  return std::ranges::equal(element.name, lower_case, [](char a, char b) { return a == b || (b >= 'a' && b <= 'z' && (a | 0x20) == b); });
}

// Where a program's declarations end (its first instruction), 0: malformed; `temps_at`: dcl_temps' count (0: none).
inline size_t FirstInstruction(const std::vector<uint32_t>& tokens, size_t* temps_at) {
  size_t first_instruction = 2;
  while (first_instruction < tokens.size()) {
    const uint32_t opcode = tokens[first_instruction] & 0x7FF;
    const bool declaration = (opcode >= 88 && opcode <= 106) || (opcode >= 143 && opcode <= 162) || opcode == 206
                             || opcode == OP_CUSTOMDATA;  // an immediate constant buffer; a comment or debug data (Divinity 2's)
    if (!declaration) break;
    const size_t length = Length(tokens, first_instruction);
    if (length == 0) return 0;
    if (opcode == OP_DCL_TEMPS) *temps_at = first_instruction + 1;
    first_instruction += length;
  }
  return (first_instruction >= tokens.size() ? 0 : first_instruction);
}

// An instruction's first operand, past its extended opcode tokens.
inline size_t FirstOperand(const std::vector<uint32_t>& tokens, size_t at) {
  size_t next = at;
  while ((tokens[next] >> 31) != 0) ++next;
  return next + 1;
}

// One operand at `at` moved for another run of a vertex shader's program (Repeat): temporaries up by `temps`, outputs into the temporaries from
// `outputs_at`, a constant buffer's as `move_constant` says (the tokens, the operand's place, its slot's and row's places, 0: not a plain number;
// false: refused). Returns its length; 0: malformed or refused.
inline size_t MoveOperand(std::vector<uint32_t>* tokens, size_t at, size_t end, uint32_t temps, uint32_t outputs_at, const auto& move_constant) {
  constexpr uint32_t TEMP = 0;
  constexpr uint32_t OUTPUT = 2;
  constexpr uint32_t CONSTANT_BUFFER = 8;
  if (at >= end) return 0;
  const uint32_t token = (*tokens)[at];
  const uint32_t type = (token >> 12) & 0xFF;
  size_t next = at + 1;
  if ((token >> 31) != 0) {
    while (next < end && ((*tokens)[next] >> 31) != 0) ++next;
    ++next;
  }
  if (type == OPERAND_IMMEDIATE) next += (((token & 3) == 1) ? 1 : 4);
  const uint32_t dimensions = (token >> 20) & 3;
  std::array<size_t, 2> index_at = {};
  for (uint32_t dimension = 0; dimension < dimensions; ++dimension) {
    const uint32_t representation = (token >> (22 + 3 * dimension)) & 7;
    if (representation == 0 || representation == 3) {
      if (next >= end) return 0;
      if (representation == 0 && dimension < 2) index_at[dimension] = next;
      ++next;
    } else if (representation == 1 || representation == 4) {
      next += 2;
    }
    if (representation >= 2) {
      const size_t nested = MoveOperand(tokens, next, end, temps, outputs_at, move_constant);
      if (nested == 0) return 0;
      next += nested;
    }
  }
  if (next > end) return 0;
  if (type == TEMP && dimensions == 1 && index_at[0] != 0) {
    (*tokens)[index_at[0]] += temps;
  } else if (type == OUTPUT && dimensions == 1 && index_at[0] != 0) {
    (*tokens)[index_at[0]] += outputs_at;
    (*tokens)[at] = token & ~(0xFFu << 12);
  } else if (type == TEMP || type == OUTPUT) {
    return 0;
  } else if (type == CONSTANT_BUFFER && dimensions == 2 && !move_constant(tokens, at, index_at)) {
    return 0;
  }
  return next - at;
}

constexpr uint32_t OUTPUT_REGISTERS = 32;

// A vertex shader's program that can run again before its only `ret`, its last instruction. Loops are fine; a second ret, calls and indexed
// temporaries aren't (`ret_at` 0).
struct RepeatableProgram {
  size_t first_instruction = 0;
  size_t temps_at = 0;  // dcl_temps' count
  size_t ret_at = 0;
};

inline RepeatableProgram FindRepeatable(const std::vector<uint32_t>& tokens) {
  if (tokens.empty() || (tokens[0] >> 16) != 1) return {};
  RepeatableProgram program;
  program.first_instruction = FirstInstruction(tokens, &program.temps_at);
  if (program.first_instruction == 0 || program.temps_at == 0) return {};
  for (size_t at = 2; at < program.first_instruction; at += Length(tokens, at)) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode == OP_DCL_INDEXABLE_TEMP || opcode == OP_DCL_FUNCTION_BODY) return {};
  }
  for (size_t at = program.first_instruction; at < tokens.size();) {
    const size_t length = Length(tokens, at);
    if (length == 0) return {};
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode == OP_RETC || opcode == OP_CALL || opcode == OP_CALLC || opcode == OP_LABEL || program.ret_at != 0) return {};
    if (opcode == OP_RET) program.ret_at = at;
    at += length;
  }
  return program;
}

// The instructions of `program` for one more run (MoveOperand). Empty: refused.
inline std::vector<uint32_t> Repeat(const std::vector<uint32_t>& tokens, const RepeatableProgram& program, uint32_t temps, uint32_t outputs_at,
                                    const auto& move_constant) {
  std::vector<uint32_t> copy(tokens.begin() + static_cast<std::ptrdiff_t>(program.first_instruction),
                             tokens.begin() + static_cast<std::ptrdiff_t>(program.ret_at));
  for (size_t at = 0; at < copy.size();) {
    const size_t length = Length(copy, at);
    if (length == 0) return {};
    if ((copy[at] & 0x7FF) != OP_CUSTOMDATA) {
      const size_t end = at + length;
      size_t next = FirstOperand(copy, at);
      while (next < end) {
        const size_t moved = MoveOperand(&copy, next, end, temps, outputs_at, move_constant);
        if (moved == 0) return {};
        next += moved;
      }
    }
    at += length;
  }
  return copy;
}

}  // namespace internal

// The soldiers' two numbers in the game's own compiled shaders (R-2397): which record (instance) and which triangle a pixel shows, for the pass
// that makes their motion afterwards. The vertex shader hands the record on in v12.x, nothing recompiled; the triangle's number comes alone in
// v13.x, from a fast geometry shader (NVAPI's, FastGeometryShader) or from the vertex number, or the pixel shader reads SV_PrimitiveID itself.
constexpr uint32_t RECORD_REGISTER = 12;
constexpr uint32_t NUMBER_REGISTER = 13;
constexpr uint32_t RECORD_BUFFER = 10;  // b10[0].x: the draw's first record

// Which parts (bits 0 to 3: x to w) of each input register a pixel shader reads.
using PartMasks = std::array<uint8_t, 32>;

// Where the pixel shader finds the triangle's number: v13.x, or SV_PrimitiveID of its own.
enum class NumberSource : uint8_t { REGISTER, PRIMITIVE_ID };

// ONE_VERTEX: NVIDIA's fast geometry shader, vertex 0 alone handed on (NvAPI_D3D11_CreateFastGeometryShaderExplicit, nvapi.h:13780-13822).
// THREE_VERTICES: the ordinary geometry shader of the same, which NvAPI_D3D11_CreateFastGeometryShader converts itself (:13829-13864).
enum class FastGeometryForm : uint8_t { ONE_VERTEX, THREE_VERTICES };

namespace internal {

// The program types of a version token (from bit 16), the operand types and system values the numbers use.
constexpr uint32_t PIXEL_PROGRAM = 0;
constexpr uint32_t VERTEX_PROGRAM = 1;
constexpr uint32_t GEOMETRY_PROGRAM = 2;
constexpr uint32_t OPERAND_TEMP = 0;
constexpr uint32_t OPERAND_INPUT = 1;
constexpr uint32_t OPERAND_OUTPUT = 2;
constexpr uint32_t OPERAND_PRIMITIVE_ID = 11;
constexpr uint32_t OPERAND_STREAM = 16;
constexpr uint32_t VALUE_POSITION = 1;
constexpr uint32_t VALUE_VERTEX_ID = 6;
constexpr uint32_t VALUE_PRIMITIVE_ID = 7;
constexpr uint32_t VALUE_INSTANCE_ID = 8;
constexpr uint32_t TYPE_UINT = 1;
constexpr uint32_t TYPE_FLOAT = 3;

// Operands with four components and one immediate index: a mask (destinations, declarations), one component (sources).
constexpr uint32_t MaskedOperand(uint32_t type, uint32_t mask) { return 2u | (mask << 4) | (type << 12) | (1u << 20); }
constexpr uint32_t ComponentOperand(uint32_t type, uint32_t component) { return 2u | (2u << 2) | (component << 4) | (type << 12) | (1u << 20); }

// A shader of `program_type` open for the number patches: its program (every instruction inside it, its first operand too) and both signatures.
struct OpenShader {
  Program program;
  size_t input_chunk = 0;
  size_t output_chunk = 0;
  std::vector<Element> inputs;
  std::vector<Element> outputs;
  size_t first_instruction = 0;
  size_t temps_at = 0;
};

inline bool Open(std::span<const uint8_t> code, uint32_t program_type, OpenShader* shader) {
  shader->program = Read(code);
  const std::vector<uint32_t>& tokens = shader->program.tokens;
  if (tokens.empty() || (tokens[0] >> 16) != program_type || ((tokens[0] >> 4) & 0xF) < 4) return false;
  const bool streams = (program_type == GEOMETRY_PROGRAM);
  shader->input_chunk = FindChunk(code, shader->program, "ISGN");
  shader->output_chunk = (streams ? FindChunk(code, shader->program, "OSG5") : FindChunk(code, shader->program, "OSGN"));
  const size_t chunks = shader->program.offsets.size();
  if (shader->input_chunk == chunks || shader->output_chunk == chunks) return false;
  if (!ReadElements(code, shader->program, shader->input_chunk, &shader->inputs)) return false;
  if (!ReadElements(code, shader->program, shader->output_chunk, &shader->outputs, streams)) return false;
  for (size_t at = 2; at < tokens.size();) {
    const size_t length = Length(tokens, at);
    if (length == 0) return false;
    if ((tokens[at] & 0x7FF) != OP_CUSTOMDATA) {
      size_t token = at;
      while (token < at + length && (tokens[token] >> 31) != 0) ++token;
      if (token == at + length) return false;
    }
    at += length;
  }
  shader->first_instruction = FirstInstruction(tokens, &shader->temps_at);
  return shader->first_instruction != 0;
}

// `added` declarations behind the last one of the opcodes `first` to `last` (none: behind the global flags).
inline void AddDeclarations(std::vector<uint32_t>* tokens, uint32_t first, uint32_t last, std::initializer_list<uint32_t> added) {
  size_t behind = 2;
  for (size_t at = 2; at < tokens->size(); at += Length(*tokens, at)) {
    const uint32_t opcode = (*tokens)[at] & 0x7FF;
    if ((opcode >= first && opcode <= last) || opcode == OP_DCL_GLOBAL_FLAGS) behind = at + Length(*tokens, at);
  }
  tokens->insert(tokens->begin() + static_cast<std::ptrdiff_t>(behind), added);
}

// SV_Position's `parts` (bits 0 to 3: x to w) read by a pixel shader's program: its declaration widened, or added where it declares none.
// False: malformed.
inline bool ReadPosition(std::vector<uint32_t>* tokens, uint32_t position_register, uint32_t parts) {
  constexpr uint32_t LINEAR_NOPERSPECTIVE = 4u << 11;  // D3D10_SB_INTERPOLATION_MODE
  size_t temps_at = 0;
  const size_t first_instruction = FirstInstruction(*tokens, &temps_at);
  for (size_t at = 2; at < first_instruction; at += Length(*tokens, at)) {
    Operand input;
    if (((*tokens)[at] & 0x7FF) != OP_DCL_INPUT_PS_SIV) continue;
    if (ParseOperand(*tokens, at + 1, at + Length(*tokens, at), &input) == 0) return false;
    if (input.index[0] != position_register) continue;
    (*tokens)[at + 1] |= parts << 4;
    return true;
  }
  AddDeclarations(tokens, OP_DCL_RESOURCE, OP_DCL_SAMPLER,
                  {OP_DCL_INPUT_PS_SIV | LINEAR_NOPERSPECTIVE | (4u << 24), MaskedOperand(OPERAND_INPUT, parts), position_register, VALUE_POSITION});
  return first_instruction != 0;
}

// `mov o5.x, l(0)`, which the patches below write, made the drawn triangle's own normal: normalize(cross(ddx(place), ddy(place))) of the place the
// pixel's ray x its view depth gives [NV: RTXDI FullSample RasterizedGBuffer.hlsl:146-147, cross(ddy, ddx) in a right-handed world], packed as hers (:208 ndirToOctUnorm32; Donut utils.hlsli:59-95:
// an octahedron, 16 bits a part from 0 to 65534, cut off). SV_Position is read whole. The rows unbound: no number, 0. `mark` (not 0) in its place: a
// value that is no normal. Left at 0 where the program has a buffer of its own at FACE_ROWS_SLOT. False: malformed.
inline bool WriteFace(std::vector<uint32_t>* tokens, uint32_t position_register, uint32_t mark) {
  constexpr uint32_t OPERAND_CONSTANTS = 8;
  constexpr uint32_t SATURATE = 1u << 13;
  constexpr std::array<uint32_t, 5> NONE = {OP_MOV | (5u << 24), MaskedOperand(OPERAND_OUTPUT, 0x1), FACE_TARGET, IMMEDIATE_SCALAR, 0u};
  size_t temps_at = 0;
  size_t first_instruction = FirstInstruction(*tokens, &temps_at);
  if (first_instruction == 0) return false;
  for (size_t at = 2; at < first_instruction; at += Length(*tokens, at)) {
    Operand buffer;
    if (mark != 0 || ((*tokens)[at] & 0x7FF) != OP_DCL_CONSTANT_BUFFER) continue;
    if (ParseOperand(*tokens, at + 1, at + Length(*tokens, at), &buffer) == 0) return false;
    if (buffer.index[0] == FACE_ROWS_SLOT) return true;
  }
  if (mark == 0 && temps_at == 0) {
    tokens->insert(tokens->begin() + static_cast<std::ptrdiff_t>(first_instruction), {OP_DCL_TEMPS | (2u << 24), 0u});
    temps_at = first_instruction + 1;
    first_instruction += 2;
  }
  size_t face_at = first_instruction;
  while (face_at < tokens->size() && !std::ranges::equal(std::span(*tokens).subspan(face_at, std::min(NONE.size(), tokens->size() - face_at)), NONE)) {
    face_at += Length(*tokens, face_at);
  }
  if (face_at >= tokens->size()) return false;
  if (mark != 0) {
    (*tokens)[face_at + 4] = mark;
    return true;
  }

  using Source = std::vector<uint32_t>;
  const uint32_t place = (*tokens)[temps_at];
  const uint32_t dx = place + 1;
  const uint32_t dy = place + 2;
  constexpr uint32_t MODIFIER_ABS = 1u | (2u << 6);  // an extended operand's modifier
  constexpr uint32_t MODIFIER_NEGATED = 1u | (1u << 6);
  constexpr uint32_t MODIFIER_NEGATED_ABS = 1u | (3u << 6);
  const auto read = [](uint32_t type, uint32_t reg, std::array<uint32_t, 4> parts, uint32_t modifier = 0u) -> Source {
    const uint32_t operand = 2u | (1u << 2) | ((parts[0] | (parts[1] << 2) | (parts[2] << 4) | (parts[3] << 6)) << 4) | (type << 12) | (1u << 20);
    return (modifier != 0u) ? Source{operand | 0x80000000u, modifier, reg} : Source{operand, reg};
  };
  const auto temp = [&](uint32_t reg, std::array<uint32_t, 4> parts, uint32_t modifier = 0u) { return read(OPERAND_TEMP, reg, parts, modifier); };
  const auto number = [](float value) -> Source { return {IMMEDIATE_SCALAR, std::bit_cast<uint32_t>(value)}; };
  const auto row = [](uint32_t index) -> Source { return {2u | (1u << 2) | (0xA4u << 4) | (OPERAND_CONSTANTS << 12) | (2u << 20), FACE_ROWS_SLOT, index}; };
  std::vector<uint32_t> face;
  const auto emit = [&face](uint32_t opcode, std::array<uint32_t, 2> to, std::initializer_list<Source> sources) {
    const size_t at = face.size();
    face.insert(face.end(), {opcode, to[0], to[1]});
    for (const Source& source : sources) face.insert(face.end(), source.begin(), source.end());
    face[at] |= static_cast<uint32_t>(face.size() - at) << 24;
  };
  const auto into = [](uint32_t reg, uint32_t mask) { return std::array<uint32_t, 2>{MaskedOperand(OPERAND_TEMP, mask), reg}; };
  constexpr std::array<uint32_t, 4> XYZ = {0, 1, 2, 0};
  constexpr std::array<uint32_t, 4> XY = {0, 1, 0, 0};
  constexpr std::array<uint32_t, 4> YZX = {1, 2, 0, 1};
  constexpr std::array<uint32_t, 4> ZXY = {2, 0, 1, 2};
  constexpr std::array<uint32_t, 4> X = {0, 0, 0, 0};
  constexpr std::array<uint32_t, 4> Y = {1, 1, 1, 1};
  constexpr std::array<uint32_t, 4> Z = {2, 2, 2, 2};
  constexpr std::array<uint32_t, 4> W = {3, 3, 3, 3};
  const bool model_5 = (((*tokens)[0] >> 4) & 0xF) >= 5;
  // place = float3(dot(rows[k].xyz, float3(position.xy, 1))) * position.w
  emit(OP_MOV, into(dy, 0x3), {read(OPERAND_INPUT, position_register, XY)});
  emit(OP_MOV, into(dy, 0x4), {number(1.f)});
  for (uint32_t part = 0; part < 3; ++part) emit(OP_DP3, into(place, 1u << part), {row(part), temp(dy, XYZ)});
  emit(OP_MUL, into(place, 0x7), {temp(place, XYZ), read(OPERAND_INPUT, position_register, W)});
  emit(model_5 ? OP_DERIV_RTX_COARSE : OP_DERIV_RTX, into(dx, 0x7), {temp(place, XYZ)});
  emit(model_5 ? OP_DERIV_RTY_COARSE : OP_DERIV_RTY, into(dy, 0x7), {temp(place, XYZ)});
  // place = normalize(cross(dx, dy)): hers the other way round, as the games' world is left-handed (det(right, up, forward) > 0), so it looks to the camera
  emit(OP_MUL, into(place, 0x7), {temp(dx, ZXY), temp(dy, YZX)});
  emit(OP_MAD, into(place, 0x7), {temp(dx, YZX), temp(dy, ZXY), temp(place, XYZ, MODIFIER_NEGATED)});
  emit(OP_DP3, into(place, 0x8), {temp(place, XYZ), temp(place, XYZ)});
  emit(OP_RSQ, into(place, 0x8), {temp(place, W)});
  emit(OP_MUL, into(place, 0x7), {temp(place, XYZ), temp(place, W)});
  // dx.xy = place.xy / (|x| + |y| + |z|); below z = 0: (1 - |dx.yx|) * (dx.xy >= 0 ? 1 : -1)
  emit(OP_ADD, into(place, 0x8), {temp(place, X, MODIFIER_ABS), temp(place, Y, MODIFIER_ABS)});
  emit(OP_ADD, into(place, 0x8), {temp(place, W), temp(place, Z, MODIFIER_ABS)});
  emit(OP_DIV, into(dx, 0x3), {temp(place, XY), temp(place, W)});
  emit(OP_ADD, into(dy, 0x3), {number(1.f), temp(dx, {1, 0, 1, 1}, MODIFIER_NEGATED_ABS)});
  emit(OP_GE, into(dx, 0xC), {temp(dx, {0, 0, 0, 1}), number(0.f)});
  emit(OP_MOVC, into(dy, 0x3), {temp(dx, {2, 3, 2, 2}), temp(dy, XY), temp(dy, XY, MODIFIER_NEGATED)});
  emit(OP_LT, into(place, 0x4), {temp(place, Z), number(0.f)});
  emit(OP_MOVC, into(dx, 0x3), {temp(place, Z), temp(dy, XY), temp(dx, XY)});
  // ftou(saturate(dx.xy * 0.5 + 0.5) * 65534), y in the upper half
  emit(OP_MAD | SATURATE, into(dx, 0x3), {temp(dx, XY), number(0.5f), number(0.5f)});
  emit(OP_MUL, into(dx, 0x3), {temp(dx, XY), number(65534.f)});
  emit(OP_FTOU, into(dx, 0x3), {temp(dx, XY)});
  emit(OP_ISHL, into(dx, 0x2), {temp(dx, Y), Source{IMMEDIATE_SCALAR, 16u}});
  emit(OP_OR, {MaskedOperand(OPERAND_OUTPUT, 0x1), FACE_TARGET}, {temp(dx, X), temp(dx, Y)});
  const auto none = tokens->begin() + static_cast<std::ptrdiff_t>(face_at);
  tokens->insert(tokens->erase(none, none + NONE.size()), face.begin(), face.end());
  (*tokens)[temps_at] += 3;
  constexpr std::array<uint32_t, 4> ROWS = ConstantBufferDeclaration(FACE_ROWS_SLOT, 3);
  AddDeclarations(tokens, OP_DCL_CONSTANT_BUFFER, OP_DCL_CONSTANT_BUFFER, {ROWS[0], ROWS[1], ROWS[2], ROWS[3]});
  return ReadPosition(tokens, position_register, 0xF);
}

}  // namespace internal

// The in-draw object motion (object_motion.hpp) in the game's pixel shader `code`: its motion vertex shader's MOTION0
// and MOTION1 in at `motion_register` and the next (this frame's and last frame's clip positions, x and y in render
// pixels, without the jitter), first thing the motion (to where the surface was; 0 where it was behind or on last
// frame's camera plane) into SV_Target6.xy and the surface's depth into SV_Target7.x (a discarded pixel writes neither),
// in one temporary register more. Empty: not patched (not a shader model 4 / 5 pixel shader with ISGN / OSGN, outputs
// other than targets 0-5, inputs of its own at those registers).
// `surface`: SV_Target7.x is STANDING_WORD's where the motion's depth is 0, SV_Target7.y the view depth (SV_Position.w) and SV_Target5
// the triangle's normal or `face_mark` (internal::WriteFace), both 0 in a shader without SV_Position (its own outputs: targets 0-4). `plant`: the view depth
// below 0.
inline std::vector<uint8_t> AddMotionTargets(std::span<const uint8_t> code, uint32_t motion_register, bool surface = false, bool plant = false, uint32_t face_mark = 0) {
  Program program = Read(code);
  // The version token: the program type from bit 16 (0: pixel), the major version in bits 4-7.
  if (program.tokens.empty() || (program.tokens[0] >> 16) != 0 || ((program.tokens[0] >> 4) & 0xF) < 4) return {};
  const size_t input_chunk = internal::FindChunk(code, program, "ISGN");
  const size_t output_chunk = internal::FindChunk(code, program, "OSGN");
  if (input_chunk == program.offsets.size() || output_chunk == program.offsets.size()) return {};
  std::vector<internal::Element> inputs;
  std::vector<internal::Element> outputs;
  if (!internal::ReadElements(code, program, input_chunk, &inputs) || !internal::ReadElements(code, program, output_chunk, &outputs)) return {};
  for (const internal::Element& input : inputs) {
    if (input.reg == motion_register || input.reg == motion_register + 1) return {};
  }
  // Its targets (and a coverage mask, which drops the motion with the rest), no depth of its own.
  for (const internal::Element& output : outputs) {
    const bool target = internal::Named(output, "sv_target");
    if (target && output.reg >= (surface ? FACE_TARGET : MOTION_TARGET)) return {};
    if (!target && !internal::Named(output, "sv_coverage")) return {};
  }
  const auto position = (surface ? std::ranges::find(inputs, internal::VALUE_POSITION, &internal::Element::system_value) : inputs.end());
  const std::optional<uint32_t> position_register = (position != inputs.end() ? std::optional(position->reg) : std::nullopt);
  if (position_register) {
    position->rw_mask |= 0xF;
  }
  const auto game_target = std::ranges::find_if(outputs, [&](const internal::Element& output) { return internal::Named(output, "sv_target"); });
  if (game_target == outputs.end()) return {};
  // MOTION0 / MOTION1 among the inputs by register (system values such as SV_IsFrontFace can sit above them); the
  // motion's targets after the game's.
  const auto inputs_above = std::ranges::find_if(inputs, [&](const internal::Element& input) { return input.reg > motion_register; });
  inputs.insert(inputs_above, {{.name = "MOTION", .index = 0, .component_type = 3, .reg = motion_register, .mask = 0xF, .rw_mask = 0xF},
                               {.name = "MOTION", .index = 1, .component_type = 3, .reg = motion_register + 1, .mask = 0xF, .rw_mask = 0xB}});
  const std::string target_name = game_target->name;
  const uint32_t target_value = game_target->system_value;
  const auto targets_end = std::ranges::find_if(outputs, [&](const internal::Element& output) { return !internal::Named(output, "sv_target"); });
  outputs.insert(targets_end, {{.name = target_name, .index = MOTION_TARGET, .system_value = target_value, .component_type = 3,
                                .reg = MOTION_TARGET, .mask = 0x3, .rw_mask = 0xC},
                               {.name = target_name, .index = MOTION_DEPTH_TARGET, .system_value = target_value,
                                .component_type = 3, .reg = MOTION_DEPTH_TARGET, .mask = 0x1, .rw_mask = 0xE}});
  if (surface) {
    const auto motion_target = std::ranges::find_if(outputs, [](const internal::Element& output) { return output.reg == MOTION_TARGET && internal::Named(output, "sv_target"); });
    motion_target[1].mask = 0x3;
    motion_target[1].rw_mask = 0xC;
    outputs.insert(motion_target, {.name = target_name, .index = FACE_TARGET, .system_value = target_value, .component_type = internal::TYPE_UINT,
                                   .reg = FACE_TARGET, .mask = 0x1, .rw_mask = 0xE});
  }

  // The program: the declarations (resources, inputs, outputs, temporaries, immediate constants) end at its first
  // instruction; the motion's declarations and instructions go there.
  std::vector<uint32_t>& tokens = program.tokens;
  size_t temps_at = 0;
  const size_t first_instruction = internal::FirstInstruction(tokens, &temps_at);
  if (first_instruction == 0) return {};
  const uint32_t temp = (temps_at != 0 ? tokens[temps_at] : 0u);
  // Operands with 4 components and a 1D immediate index: a mask (destinations) or a swizzle (sources).
  constexpr uint32_t TEMP = 0;
  constexpr uint32_t INPUT = 1;
  constexpr uint32_t OUTPUT = 2;
  const auto masked = [](uint32_t type, uint32_t mask) { return 2u | (mask << 4) | (type << 12) | (1u << 20); };
  const auto swizzled = [](uint32_t type, uint32_t x, uint32_t y, uint32_t z, uint32_t w) {
    return 2u | (1u << 2) | ((x | (y << 2) | (z << 4) | (w << 6)) << 4) | (type << 12) | (1u << 20);
  };
  constexpr uint32_t NEGATED = 0x80000000u;  // an extended operand token follows: modifier (1), negate (1 << 6)
  const uint32_t current = motion_register;
  const uint32_t previous = motion_register + 1;
  std::vector<uint32_t> motion = {
      OP_DCL_INPUT_PS | (2u << 11) | (3u << 24), masked(INPUT, 0xF), current,  // linear
      OP_DCL_INPUT_PS | (2u << 11) | (3u << 24), masked(INPUT, 0xF), previous,
      OP_DCL_OUTPUT | (3u << 24), masked(OUTPUT, 0x3), MOTION_TARGET,
      OP_DCL_OUTPUT | (3u << 24), masked(OUTPUT, (surface ? 0x3 : 0x1)), MOTION_DEPTH_TARGET,
  };
  if (surface) {
    motion.insert(motion.end(), {OP_DCL_OUTPUT | (3u << 24), masked(OUTPUT, 0x1), FACE_TARGET});
  }
  if (temps_at != 0) {
    tokens[temps_at] = temp + 1;
  } else {
    motion.insert(motion.end(), {OP_DCL_TEMPS | (2u << 24), 1u});
  }
  motion.insert(motion.end(), {
      // div r.xy, current.xyxx, current.wwww; div r.zw, previous.xxxy, previous.wwww
      OP_DIV | (7u << 24), masked(TEMP, 0x3), temp, swizzled(INPUT, 0, 1, 0, 0), current, swizzled(INPUT, 3, 3, 3, 3), current,
      OP_DIV | (7u << 24), masked(TEMP, 0xC), temp, swizzled(INPUT, 0, 0, 0, 1), previous, swizzled(INPUT, 3, 3, 3, 3), previous,
      // add r.xy, r.zwzz, -r.xyxx
      OP_ADD | (8u << 24), masked(TEMP, 0x3), temp, swizzled(TEMP, 2, 3, 2, 2), temp,
      swizzled(TEMP, 0, 1, 0, 0) | NEGATED, 1u | (1u << 6), temp,
      // Behind or on last frame's camera plane (previous w <= 0, or not a number): no motion, as NVIDIA's (DLSS guide
      // 310.6.0 3.6.1.1's resolve shader; Donut's, RTXDI's and RTXPT's GetMotionVector), not a mirrored or non-finite one.
      // lt r.z, l(0.0), previous.w; and o6.xy, r.xyxx, r.zzzz
      OP_LT | (7u << 24), masked(TEMP, 0x4), temp, IMMEDIATE_SCALAR, 0u, swizzled(INPUT, 3, 3, 3, 3), previous,
      OP_AND | (7u << 24), masked(OUTPUT, 0x3), MOTION_TARGET, swizzled(TEMP, 0, 1, 0, 0), temp, swizzled(TEMP, 2, 2, 2, 2), temp,
  });
  if (!position_register) {
    motion.insert(motion.end(), {
        // div o7.x, current.zzzz, current.wwww
        OP_DIV | (7u << 24), masked(OUTPUT, 0x1), MOTION_DEPTH_TARGET, swizzled(INPUT, 2, 2, 2, 2), current,
        swizzled(INPUT, 3, 3, 3, 3), current,
    });
    if (surface) {
      motion.insert(motion.end(), {OP_MOV | (5u << 24), masked(OUTPUT, 0x2), MOTION_DEPTH_TARGET, IMMEDIATE_SCALAR, 0u});
    }
  } else {
    const uint32_t at = *position_register;
    motion.insert(motion.end(), {
        // div r.x, current.zzzz, current.wwww; or r.y, v<position>.z, STANDING_WORD; lt r.z, v<position>.z, l(1.0); and r.y, r.y, r.z
        OP_DIV | (7u << 24), masked(TEMP, 0x1), temp, swizzled(INPUT, 2, 2, 2, 2), current, swizzled(INPUT, 3, 3, 3, 3), current,
        OP_OR | (7u << 24), masked(TEMP, 0x2), temp, swizzled(INPUT, 2, 2, 2, 2), at, IMMEDIATE_SCALAR, STANDING_WORD,
        OP_LT | (7u << 24), masked(TEMP, 0x4), temp, swizzled(INPUT, 2, 2, 2, 2), at, IMMEDIATE_SCALAR, 0x3F800000u,
        OP_AND | (7u << 24), masked(TEMP, 0x2), temp, swizzled(TEMP, 1, 1, 1, 1), temp, swizzled(TEMP, 2, 2, 2, 2), temp,
        // ne r.z, r.x, l(0.0); movc o7.x, r.z, r.x, r.y; mov o7.y, v<position>.w
        OP_NE | (7u << 24), masked(TEMP, 0x4), temp, swizzled(TEMP, 0, 0, 0, 0), temp, IMMEDIATE_SCALAR, 0u,
        OP_MOVC | (9u << 24), masked(OUTPUT, 0x1), MOTION_DEPTH_TARGET, swizzled(TEMP, 2, 2, 2, 2), temp, swizzled(TEMP, 0, 0, 0, 0), temp,
        swizzled(TEMP, 1, 1, 1, 1), temp,
        OP_MOV | ((plant ? 6u : 5u) << 24), masked(OUTPUT, 0x2), MOTION_DEPTH_TARGET, swizzled(INPUT, 3, 3, 3, 3) | (plant ? NEGATED : 0u),
    });
    if (plant) {
      motion.push_back(1u | (1u << 6));
    }
    motion.push_back(at);
  }
  if (surface) {
    motion.insert(motion.end(), {OP_MOV | (5u << 24), masked(OUTPUT, 0x1), FACE_TARGET, IMMEDIATE_SCALAR, 0u});
  }
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(first_instruction), motion.begin(), motion.end());
  if (position_register && (!internal::ReadPosition(&tokens, *position_register, 0xC) || !internal::WriteFace(&tokens, *position_register, face_mark))) return {};
  tokens[1] = static_cast<uint32_t>(tokens.size());

  return internal::ReplaceChunks(code, program, input_chunk, output_chunk, inputs, outputs);
}

// The parts a pixel shader declares as read, by register; none: not a pixel shader, or malformed.
inline std::optional<PartMasks> ReadParts(std::span<const uint8_t> code) {
  internal::OpenShader shader;
  if (!internal::Open(code, internal::PIXEL_PROGRAM, &shader)) return std::nullopt;
  const std::vector<uint32_t>& tokens = shader.program.tokens;
  PartMasks parts = {};
  for (size_t at = 2; at < shader.first_instruction; at += Length(tokens, at)) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode < OP_DCL_INPUT_PS || opcode > OP_DCL_INPUT_PS_SIV) continue;
    Operand input;
    if (ParseOperand(tokens, at + 1, at + Length(tokens, at), &input) == 0 || input.index[0] >= parts.size()) return std::nullopt;
    parts[input.index[0]] |= input.select & 0xF;
  }
  return parts;
}

// A vertex shader without the output parts its pixel shader does not read (`read`, ReadParts): their declarations and writes masked, a write
// nobody reads into a spare temporary, so that the instruction's other result stays; the registers keep their numbers, and what has a system
// value (the position, clip distances) stays whole. Empty: refused (malformed, no temporaries, an output written by a computed index).
inline std::vector<uint8_t> TrimOutputs(std::span<const uint8_t> code, const PartMasks& read) {
  internal::OpenShader shader;
  if (!internal::Open(code, internal::VERTEX_PROGRAM, &shader) || shader.temps_at == 0) return {};
  PartMasks kept = read;
  for (const internal::Element& output : shader.outputs) {
    if (output.reg >= kept.size()) return {};
    if (output.system_value != 0) kept[output.reg] = 0xF;
  }
  for (internal::Element& output : shader.outputs) output.rw_mask |= output.mask & ~kept[output.reg] & 0xF;

  const std::vector<uint32_t>& tokens = shader.program.tokens;
  uint32_t temps = tokens[shader.temps_at];
  std::array<std::optional<uint32_t>, 32> spares;  // the temporary that takes an unread register's writes
  std::vector<uint32_t> trimmed(tokens.begin(), tokens.begin() + 2);
  size_t temps_at = 0;
  for (size_t at = 2; at < tokens.size();) {
    const size_t length = Length(tokens, at);
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t copy = trimmed.size();
    trimmed.insert(trimmed.end(), tokens.begin() + static_cast<std::ptrdiff_t>(at), tokens.begin() + static_cast<std::ptrdiff_t>(at + length));
    if (at + 1 == shader.temps_at) temps_at = copy + 1;
    const bool instruction = at >= shader.first_instruction && opcode != OP_CUSTOMDATA;
    at += length;
    if (!instruction && opcode != OP_DCL_OUTPUT) continue;
    const bool two_destinations = opcode == OP_IMUL || opcode == OP_SINCOS || opcode == OP_UDIV || opcode == OP_UMUL || opcode == OP_UADDC
                                  || opcode == OP_USUBB || opcode == OP_SWAPC;
    size_t next = internal::FirstOperand(trimmed, copy);
    for (uint32_t destination = 0; destination < (two_destinations ? 2u : 1u) && next < trimmed.size(); ++destination) {
      Operand operand;
      if (ParseOperand(trimmed, next, trimmed.size(), &operand) == 0) return {};
      next += operand.length;
      if (operand.type != internal::OPERAND_OUTPUT) continue;
      if (operand.relative || operand.mode != 0 || operand.length != 2 || operand.index[0] >= kept.size()) return {};
      const uint32_t mask = operand.select & kept[operand.index[0]] & 0xF;
      if (mask != 0) {
        trimmed[operand.at] = (trimmed[operand.at] & ~0xF0u) | (mask << 4);
      } else if (instruction) {
        std::optional<uint32_t>& spare = spares[operand.index[0]];
        if (!spare) spare = temps++;
        trimmed[operand.at] &= ~(0xFFu << 12);
        trimmed[operand.at + 1] = *spare;
      } else {
        trimmed.resize(copy);
      }
    }
  }
  trimmed[temps_at] = temps;
  trimmed[1] = static_cast<uint32_t>(trimmed.size());
  shader.program.tokens = std::move(trimmed);
  return internal::ReplaceChunks(code, shader.program, shader.input_chunk, shader.output_chunk, shader.inputs, shader.outputs);
}

// A vertex shader that hands its record on in o12.x (b10[0].x + SV_InstanceID, a whole number) and with `vertex_number` SV_VertexID in o13.x. More than
// 16 inputs need shader model 4.1. Empty: refused (malformed, b10 or registers 12 up in use, no SV_InstanceID, an SV_VertexID of its own, more than one ret).
inline std::vector<uint8_t> AddDrawNumbers(std::span<const uint8_t> code, bool vertex_number) {
  constexpr uint32_t VERSION_4_1 = 0x00010041u;
  internal::OpenShader shader;
  if (!internal::Open(code, internal::VERTEX_PROGRAM, &shader)) return {};
  if (std::ranges::any_of(shader.outputs, [](const internal::Element& output) { return output.reg >= RECORD_REGISTER; })) return {};
  const auto instance = std::ranges::find(shader.inputs, internal::VALUE_INSTANCE_ID, &internal::Element::system_value);
  if (instance == shader.inputs.end() || instance->mask != 1 || instance->rw_mask != 1) return {};
  const uint32_t instance_register = instance->reg;
  std::vector<uint32_t>& tokens = shader.program.tokens;
  size_t ret_at = 0;
  for (size_t at = 2; at < tokens.size(); at += Length(tokens, at)) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode == OP_DCL_CONSTANT_BUFFER) {
      Operand buffer;
      if (ParseOperand(tokens, at + 1, at + Length(tokens, at), &buffer) == 0 || buffer.index[0] == RECORD_BUFFER) return {};
    } else if (opcode == OP_RET || opcode == OP_RETC) {
      if (ret_at != 0 || opcode == OP_RETC) return {};
      ret_at = at;
    }
  }
  if (ret_at == 0) return {};

  // iadd o12.x, cb10[0].xxxx, v<instance>.x
  std::vector<uint32_t> numbers = {
      OP_IADD | (8u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 1), RECORD_REGISTER, 0x00208006u, RECORD_BUFFER, 0,
      internal::ComponentOperand(internal::OPERAND_INPUT, 0), instance_register};
  shader.outputs.push_back({.name = "DRAWNUMBER", .index = 0, .component_type = internal::TYPE_UINT, .reg = RECORD_REGISTER, .mask = 0x1, .rw_mask = 0xE});
  uint32_t vertex_register = 0;
  if (vertex_number) {
    for (const internal::Element& input : shader.inputs) {
      if (input.system_value == internal::VALUE_VERTEX_ID) return {};
      vertex_register = std::max(vertex_register, input.reg);
    }
    if (++vertex_register >= 32) return {};
    // mov o13.x, v<vertex>.x
    numbers.insert(numbers.end(), {OP_MOV | (5u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 1), NUMBER_REGISTER,
                                   internal::ComponentOperand(internal::OPERAND_INPUT, 0), vertex_register});
    shader.inputs.push_back({.name = "SV_VertexID", .system_value = internal::VALUE_VERTEX_ID, .component_type = internal::TYPE_UINT, .reg = vertex_register, .mask = 0x1, .rw_mask = 0x1});
    shader.outputs.push_back({.name = "DRAWNUMBER", .index = 1, .component_type = internal::TYPE_UINT, .reg = NUMBER_REGISTER, .mask = 0x1, .rw_mask = 0xE});
    if (vertex_register >= 16) tokens[0] = std::max(tokens[0], VERSION_4_1);
  }
  // From the back, so that the places found stay.
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(ret_at), numbers.begin(), numbers.end());
  constexpr std::array<uint32_t, 4> BUFFER = ConstantBufferDeclaration(RECORD_BUFFER, 1);
  internal::AddDeclarations(&tokens, OP_DCL_CONSTANT_BUFFER, OP_DCL_CONSTANT_BUFFER, {BUFFER[0], BUFFER[1], BUFFER[2], BUFFER[3]});
  internal::AddDeclarations(&tokens, OP_DCL_OUTPUT, OP_DCL_OUTPUT_SIV, {OP_DCL_OUTPUT | (3u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 1), RECORD_REGISTER});
  if (vertex_number) {
    internal::AddDeclarations(&tokens, OP_DCL_OUTPUT, OP_DCL_OUTPUT_SIV, {OP_DCL_OUTPUT | (3u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 1), NUMBER_REGISTER});
    internal::AddDeclarations(&tokens, OP_DCL_INPUT, OP_DCL_INPUT_SIV,
                              {OP_DCL_INPUT_SGV | (4u << 24), internal::MaskedOperand(internal::OPERAND_INPUT, 1), vertex_register, internal::VALUE_VERTEX_ID});
  }
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return internal::ReplaceChunks(code, shader.program, shader.input_chunk, shader.output_chunk, shader.inputs, shader.outputs);
}

// A pixel shader that also writes what it shows: SV_Target6.xy = (record, triangle number) as floats, SV_Target7.x = 2 + its SV_Position.z (the mark of
// these draws; the cleared target and AddMotionTargets' depths lie below 2). First thing, so that a discard drops them with the rest. Empty: refused
// (malformed, targets 6 up or registers 12 and 13 in use, an output that is no target, no SV_Position, an SV_PrimitiveID of its own for PRIMITIVE_ID).
// `surface`: SV_Target7.y the view depth and SV_Target5 the normal or `face_mark` too (AddMotionTargets; its own outputs: targets 0-4). `plant`: that depth
// below 0.
inline std::vector<uint8_t> AddDrawNumbersToPixel(std::span<const uint8_t> code, NumberSource source, bool surface = false, bool plant = false, uint32_t face_mark = 0) {
  internal::OpenShader shader;
  if (!internal::Open(code, internal::PIXEL_PROGRAM, &shader)) return {};
  const bool own_number = (source == NumberSource::PRIMITIVE_ID);
  for (const internal::Element& input : shader.inputs) {
    if (input.reg == RECORD_REGISTER || input.reg == NUMBER_REGISTER) return {};
    if (own_number && input.system_value == internal::VALUE_PRIMITIVE_ID) return {};
  }
  size_t targets_end = 0;
  for (size_t index = 0; index < shader.outputs.size(); ++index) {
    const internal::Element& output = shader.outputs[index];
    if (internal::Named(output, "sv_target")) {
      if (output.reg >= (surface ? FACE_TARGET : MOTION_TARGET)) return {};
      targets_end = index + 1;
    } else if (!internal::Named(output, "sv_coverage")) {
      return {};
    }
  }
  const auto position = std::ranges::find(shader.inputs, internal::VALUE_POSITION, &internal::Element::system_value);
  if (targets_end == 0 || position == shader.inputs.end()) return {};
  const uint32_t position_register = position->reg;
  const uint32_t position_parts = (surface ? 0xC : 0x4);
  position->rw_mask |= static_cast<uint8_t>(surface ? 0xF : position_parts);
  const auto inputs_above = std::ranges::find_if(shader.inputs, [](const internal::Element& input) { return input.reg > NUMBER_REGISTER; });
  shader.inputs.insert(inputs_above, {{.name = "DRAWNUMBER", .index = 0, .component_type = internal::TYPE_UINT, .reg = RECORD_REGISTER, .mask = 0x1, .rw_mask = 0x1},
                                      {.name = (own_number ? "SV_PrimitiveID" : "DRAWNUMBER"),
                                       .index = (own_number ? 0u : 1u),
                                       .system_value = (own_number ? internal::VALUE_PRIMITIVE_ID : 0u),
                                       .component_type = internal::TYPE_UINT,
                                       .reg = NUMBER_REGISTER,
                                       .mask = 0x1,
                                       .rw_mask = 0x1}});
  const std::string target_name = shader.outputs[targets_end - 1].name;
  const uint32_t target_value = shader.outputs[targets_end - 1].system_value;
  shader.outputs.insert(shader.outputs.begin() + static_cast<std::ptrdiff_t>(targets_end),
                        {{.name = target_name, .index = MOTION_TARGET, .system_value = target_value, .component_type = internal::TYPE_FLOAT, .reg = MOTION_TARGET, .mask = 0x3, .rw_mask = 0xC},
                         {.name = target_name, .index = MOTION_DEPTH_TARGET, .system_value = target_value, .component_type = internal::TYPE_FLOAT, .reg = MOTION_DEPTH_TARGET,
                          .mask = static_cast<uint8_t>(surface ? 0x3 : 0x1), .rw_mask = static_cast<uint8_t>(surface ? 0xC : 0xE)}});
  if (surface) {
    shader.outputs.insert(shader.outputs.begin() + static_cast<std::ptrdiff_t>(targets_end),
                          {.name = target_name, .index = FACE_TARGET, .system_value = target_value, .component_type = internal::TYPE_UINT, .reg = FACE_TARGET, .mask = 0x1, .rw_mask = 0xE});
  }

  std::vector<uint32_t>& tokens = shader.program.tokens;
  // utof o6.x, v12.x; utof o6.y, v13.x; add o7.x, v<position>.z, l(2.0)
  const std::array<uint32_t, 17> numbers = {
      OP_UTOF | (5u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x1), MOTION_TARGET, internal::ComponentOperand(internal::OPERAND_INPUT, 0), RECORD_REGISTER,
      OP_UTOF | (5u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x2), MOTION_TARGET, internal::ComponentOperand(internal::OPERAND_INPUT, 0), NUMBER_REGISTER,
      OP_ADD | (7u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x1), MOTION_DEPTH_TARGET, internal::ComponentOperand(internal::OPERAND_INPUT, 2), position_register,
      IMMEDIATE_SCALAR, 0x40000000u};
  // mov o5.x, l(0); mov o7.y, v<position>.w (a plant's: -v<position>.w)
  std::vector<uint32_t> surface_too = {
      OP_MOV | (5u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x1), FACE_TARGET, IMMEDIATE_SCALAR, 0u,
      OP_MOV | ((plant ? 6u : 5u) << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x2), MOTION_DEPTH_TARGET,
      internal::ComponentOperand(internal::OPERAND_INPUT, 3) | (plant ? 0x80000000u : 0u)};
  if (plant) {
    surface_too.push_back(1u | (1u << 6));  // the operand's modifier: negated
  }
  surface_too.push_back(position_register);
  const auto first_instruction = static_cast<std::ptrdiff_t>(shader.first_instruction);
  if (surface) {
    tokens.insert(tokens.begin() + first_instruction, surface_too.begin(), surface_too.end());
  }
  tokens.insert(tokens.begin() + first_instruction, numbers.begin(), numbers.end());
  internal::AddDeclarations(&tokens, OP_DCL_OUTPUT, OP_DCL_OUTPUT_SIV,
                            {OP_DCL_OUTPUT | (3u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x3), MOTION_TARGET,
                             OP_DCL_OUTPUT | (3u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, (surface ? 0x3 : 0x1)), MOTION_DEPTH_TARGET});
  if (surface) {
    internal::AddDeclarations(&tokens, OP_DCL_OUTPUT, OP_DCL_OUTPUT_SIV,
                              {OP_DCL_OUTPUT | (3u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x1), FACE_TARGET});
  }
  if (!internal::ReadPosition(&tokens, position_register, position_parts) || (surface && !internal::WriteFace(&tokens, position_register, face_mark))) return {};
  constexpr uint32_t CONSTANT = 1u << 11;  // the interpolation mode (D3D10_SB_INTERPOLATION_MODE)
  const uint32_t one_component = internal::MaskedOperand(internal::OPERAND_INPUT, 0x1);
  internal::AddDeclarations(&tokens, OP_DCL_INPUT_PS, OP_DCL_INPUT_PS_SIV, {OP_DCL_INPUT_PS | CONSTANT | (3u << 24), one_component, RECORD_REGISTER});
  if (own_number) {
    internal::AddDeclarations(&tokens, OP_DCL_INPUT_PS, OP_DCL_INPUT_PS_SIV,
                              {OP_DCL_INPUT_PS_SGV | CONSTANT | (4u << 24), one_component, NUMBER_REGISTER, internal::VALUE_PRIMITIVE_ID});
  } else {
    internal::AddDeclarations(&tokens, OP_DCL_INPUT_PS, OP_DCL_INPUT_PS_SIV, {OP_DCL_INPUT_PS | CONSTANT | (3u << 24), one_component, NUMBER_REGISTER});
  }
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return internal::ReplaceChunks(code, shader.program, shader.input_chunk, shader.output_chunk, shader.inputs, shader.outputs);
}

// The geometry shader behind a vertex shader (AddDrawNumbers' without the vertex number): the parts it writes handed on unchanged and SV_PrimitiveID ALONE
// in o13.x (beside another output the fast form loses that one, measured). Empty: refused (malformed, register 13 up in use, a system value but the position).
// The bytes NVIDIA's fast functions see must pass IsFastGeometryShader first: another form is taken by them and stops the card at its first draw.
inline std::vector<uint8_t> FastGeometryShader(std::span<const uint8_t> vertex_code, FastGeometryForm form) {
  constexpr uint32_t VERSION_5_0 = 0x00020050u;
  constexpr uint32_t REFACTORING_ALLOWED = 1u << 11;
  constexpr uint32_t TRIANGLE = 3u << 11;        // D3D10_SB_PRIMITIVE
  constexpr uint32_t TRIANGLE_STRIP = 5u << 11;  // D3D10_SB_PRIMITIVE_TOPOLOGY
  constexpr uint32_t CORNERS = 3;
  constexpr uint32_t VERTEX_INPUT = 2u | (internal::OPERAND_INPUT << 12) | (2u << 20);  // v[corner][register], immediate
  // The parts `mask` of a vertex input as a source, spelled as Microsoft's compiler does: one part alone, or the first again for each part not
  // asked for (o1.xyz = v.xyzx). NvAPI_D3D11_CreateFastGeometryShader converts no other spelling (v.xyzw behind o1.xyz: NVAPI_ERROR, measured).
  const auto part_source = [](uint32_t mask) {
    const auto first = static_cast<uint32_t>(std::countr_zero(mask));
    if (std::has_single_bit(mask)) return VERTEX_INPUT | (2u << 2) | (first << 4);
    uint32_t swizzle = 0;
    for (uint32_t part = 0; part < 4; ++part) swizzle |= (((mask >> part) & 1) != 0 ? part : first) << (2 * part);
    return VERTEX_INPUT | (1u << 2) | (swizzle << 4);
  };
  constexpr uint32_t STREAM = internal::OPERAND_STREAM << 12 | (1u << 20);
  constexpr uint32_t PRIMITIVE_INPUT = internal::OPERAND_PRIMITIVE_ID << 12;
  internal::OpenShader shader;
  if (!internal::Open(vertex_code, internal::VERTEX_PROGRAM, &shader)) return {};
  std::vector<internal::Element> inputs;
  std::vector<internal::Element> outputs;
  PartMasks parts = {};
  std::vector<uint32_t> tokens = {VERSION_5_0, 0, OP_DCL_GLOBAL_FLAGS | (1u << 24) | REFACTORING_ALLOWED};
  std::vector<uint32_t> output_declarations;
  for (const internal::Element& output : shader.outputs) {
    const uint32_t written = output.mask & ~output.rw_mask & 0xFu;
    if (output.reg >= NUMBER_REGISTER || (output.system_value != 0 && output.system_value != internal::VALUE_POSITION)) return {};
    outputs.push_back(output);
    if (written == 0) continue;  // named all the same, never written: a pixel shader's signature may name it without reading it
    parts[output.reg] |= written;
    inputs.push_back(output);
    inputs.back().rw_mask = static_cast<uint8_t>(written);
    const uint32_t input_operand = VERTEX_INPUT | (written << 4);
    const uint32_t output_operand = internal::MaskedOperand(internal::OPERAND_OUTPUT, written);
    if (output.system_value == internal::VALUE_POSITION) {
      tokens.insert(tokens.end(), {OP_DCL_INPUT_SIV | (5u << 24), input_operand, CORNERS, output.reg, internal::VALUE_POSITION});
      output_declarations.insert(output_declarations.end(), {OP_DCL_OUTPUT_SIV | (4u << 24), output_operand, output.reg, internal::VALUE_POSITION});
    } else {
      tokens.insert(tokens.end(), {OP_DCL_INPUT | (4u << 24), input_operand, CORNERS, output.reg});
      output_declarations.insert(output_declarations.end(), {OP_DCL_OUTPUT | (3u << 24), output_operand, output.reg});
    }
  }
  if (std::ranges::count(outputs, internal::VALUE_POSITION, &internal::Element::system_value) != 1) return {};
  inputs.push_back({.name = "SV_PrimitiveID", .system_value = internal::VALUE_PRIMITIVE_ID, .component_type = internal::TYPE_UINT, .reg = 0xFFFFFFFFu, .mask = 0x1, .rw_mask = 0x1});
  outputs.push_back({.name = "DRAWNUMBER", .index = 1, .component_type = internal::TYPE_UINT, .reg = NUMBER_REGISTER, .mask = 0x1, .rw_mask = 0xE});
  const uint32_t corners = (form == FastGeometryForm::ONE_VERTEX ? 1u : CORNERS);
  tokens.insert(tokens.end(), {OP_DCL_INPUT | (2u << 24), PRIMITIVE_INPUT, OP_DCL_GS_INPUT_PRIMITIVE | (1u << 24) | TRIANGLE,
                               OP_DCL_STREAM | (3u << 24), STREAM, 0, OP_DCL_GS_OUTPUT_PRIMITIVE_TOPOLOGY | (1u << 24) | TRIANGLE_STRIP});
  tokens.insert(tokens.end(), output_declarations.begin(), output_declarations.end());
  tokens.insert(tokens.end(), {OP_DCL_OUTPUT | (3u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x1), NUMBER_REGISTER,
                               OP_DCL_MAX_OUTPUT_VERTEX_COUNT | (2u << 24), corners});
  for (uint32_t corner = 0; corner < corners; ++corner) {
    for (uint32_t reg = 0; reg < parts.size(); ++reg) {
      if (parts[reg] == 0) continue;
      // mov o<reg>.<parts>, v[corner][reg].<parts>
      tokens.insert(tokens.end(), {OP_MOV | (6u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, parts[reg]), reg, part_source(parts[reg]), corner, reg});
    }
    // mov o13.x, vPrim; emit_stream m0
    tokens.insert(tokens.end(), {OP_MOV | (4u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x1), NUMBER_REGISTER, PRIMITIVE_INPUT | 1u,
                                 OP_EMIT_STREAM | (3u << 24), STREAM, 0});
  }
  tokens.push_back(OP_RET | (1u << 24));
  tokens[1] = static_cast<uint32_t>(tokens.size());
  const std::vector<uint8_t> input_data = internal::WriteElements(inputs);
  const std::vector<uint8_t> output_data = internal::WriteElements(outputs, true);
  const std::span<const uint8_t> program_data(reinterpret_cast<const uint8_t*>(tokens.data()), tokens.size() * 4);
  const std::array<internal::Chunk, 3> chunks = {{{.tag = "ISGN", .data = input_data}, {.tag = "OSG5", .data = output_data}, {.tag = "SHEX", .data = program_data}}};
  return internal::WriteContainer(chunks);
}

// Whether finished bytes are exactly the ONE_VERTEX form, read from the bytes alone (nothing of FastGeometryShader is asked): a triangle in, one vertex out;
// every part that comes in copied once from vertex 0 to the same register and part, unchanged; the primitive's number alone in o13.x; one emit, the end.
inline bool IsFastGeometryShader(std::span<const uint8_t> code) {
  internal::OpenShader shader;
  if (!internal::Open(code, internal::GEOMETRY_PROGRAM, &shader)) return false;
  const std::vector<uint32_t>& tokens = shader.program.tokens;
  PartMasks declared_in = {};
  PartMasks declared_out = {};
  PartMasks copied = {};
  uint32_t number_inputs = 0;
  uint32_t numbers_copied = 0;
  uint32_t emits = 0;
  bool triangle = false;
  bool one_vertex = false;
  bool ended = false;
  for (size_t at = 2; at < tokens.size();) {
    const size_t length = Length(tokens, at);
    const uint32_t token = tokens[at];
    const uint32_t opcode = token & 0x7FF;
    const size_t end = at + length;
    if (ended || (token >> 31) != 0) return false;
    Operand first;
    if (length > 1 && opcode != OP_DCL_MAX_OUTPUT_VERTEX_COUNT && ParseOperand(tokens, at + 1, end, &first) == 0) return false;
    const bool to_output = first.type == internal::OPERAND_OUTPUT && first.mode == 0 && first.length == 2 && !first.relative && first.index[0] < copied.size();
    switch (opcode) {
      case OP_DCL_GLOBAL_FLAGS:
      case OP_DCL_STREAM:
        break;
      case OP_DCL_GS_OUTPUT_PRIMITIVE_TOPOLOGY:
        if (((token >> 11) & 0x3F) != 5) return false;  // a triangle strip
        break;
      case OP_DCL_GS_INPUT_PRIMITIVE:
        if (((token >> 11) & 0x3F) != 3) return false;
        triangle = true;
        break;
      case OP_DCL_MAX_OUTPUT_VERTEX_COUNT:
        if (length != 2 || tokens[at + 1] != 1) return false;
        one_vertex = true;
        break;
      case OP_DCL_INPUT:
      case OP_DCL_INPUT_SIV:
        if (first.type == internal::OPERAND_PRIMITIVE_ID) {
          ++number_inputs;
        } else if (first.type == internal::OPERAND_INPUT && first.mode == 0 && first.length == 3 && !first.relative && first.index[1] < NUMBER_REGISTER) {
          if ((declared_in[first.index[1]] & first.select) != 0) return false;
          declared_in[first.index[1]] |= first.select & 0xF;
        } else {
          return false;
        }
        break;
      case OP_DCL_OUTPUT:
      case OP_DCL_OUTPUT_SIV:
        if (!to_output || (declared_out[first.index[0]] & first.select) != 0) return false;
        declared_out[first.index[0]] |= first.select & 0xF;
        break;
      case OP_MOV: {
        Operand source;
        if (!to_output || emits != 0 || token != (OP_MOV | (static_cast<uint32_t>(length) << 24))) return false;
        if (ParseOperand(tokens, first.at + first.length, end, &source) == 0 || source.at + source.length != end) return false;
        if (first.index[0] == NUMBER_REGISTER) {
          if (source.type != internal::OPERAND_PRIMITIVE_ID || first.select != 0x1) return false;
          ++numbers_copied;
        } else {
          if (source.type != internal::OPERAND_INPUT || source.length != 3 || source.relative || source.mode == 0) return false;
          for (uint32_t part = 0; part < 4; ++part) {
            const uint32_t from = (source.mode == 1 ? (source.select >> (2 * part)) & 3 : source.select & 3);
            if (((first.select >> part) & 1) != 0 && from != part) return false;
          }
          if (source.index[0] != 0 || source.index[1] != first.index[0] || (copied[first.index[0]] & first.select) != 0) return false;
          copied[first.index[0]] |= first.select & 0xF;
        }
        break;
      }
      case OP_EMIT_STREAM:
        if (first.type != internal::OPERAND_STREAM || first.index[0] != 0) return false;
        ++emits;
        break;
      case OP_RET:
        ended = true;
        break;
      default:
        return false;
    }
    at = end;
  }
  if (!triangle || !one_vertex || !ended || emits != 1 || number_inputs != 1 || numbers_copied != 1 || declared_out[NUMBER_REGISTER] != 0x1) return false;
  declared_out[NUMBER_REGISTER] = 0;
  if (copied != declared_in || copied != declared_out || copied[0] != 0xF) return false;

  // The signatures say the same: each part in under the same name out, the number alone.
  PartMasks named_out = {};
  auto input = shader.inputs.begin();
  for (const internal::Element& output : shader.outputs) {
    const uint32_t written = output.mask & ~output.rw_mask & 0xFu;
    if (written == 0 && output.reg < NUMBER_REGISTER) continue;
    if (input == shader.inputs.end()) return false;
    if (input->system_value == internal::VALUE_PRIMITIVE_ID) {
      if (&output != &shader.outputs.back() || output.reg != NUMBER_REGISTER || output.system_value != 0 || written != 0x1) return false;
    } else {
      if (output.reg >= NUMBER_REGISTER || output.reg != input->reg || output.name != input->name || output.index != input->index || output.mask != input->mask
          || output.system_value != input->system_value || output.component_type != input->component_type || written != input->rw_mask) {
        return false;
      }
      named_out[output.reg] |= written;
    }
    ++input;
  }
  return input == shader.inputs.end() && shader.inputs.back().system_value == internal::VALUE_PRIMITIVE_ID && named_out == copied;
}

// A pixel shader that also writes the surface it draws: SV_Target7.x = STANDING_WORD's word of its depth ("drawn, no motion of its own"; 0 at a depth
// of 1), SV_Target7.y the view depth (SV_Position.w), SV_Target5 the triangle's normal or `face_mark` (internal::WriteFace). First thing, so that a discard drops them with the
// rest. A shader with a depth of its own (one `div oDepth, a, b` outside every block): right behind that division, the word of its depth, `b` the view depth.
// `plant`: the view depth goes out below 0 (above, at STANDING_WORD). Empty: not patched (malformed, targets 5 up in use, another output than targets, coverage and
// that depth, no target, no SV_Position).
inline std::vector<uint8_t> AddSurfaceTargets(std::span<const uint8_t> code, bool plant, uint32_t face_mark = 0) {
  constexpr uint32_t OUTPUT_DEPTH = 0x0000C001u;  // oDepth, one component, no index
  internal::OpenShader shader;
  if (!internal::Open(code, internal::PIXEL_PROGRAM, &shader)) return {};
  size_t targets_end = 0;
  bool own_depth = false;
  for (size_t index = 0; index < shader.outputs.size(); ++index) {
    const internal::Element& output = shader.outputs[index];
    if (internal::Named(output, "sv_target")) {
      if (output.reg >= FACE_TARGET) return {};
      targets_end = index + 1;
    } else if (internal::Named(output, "sv_depth")) {
      own_depth = true;
    } else if (!internal::Named(output, "sv_coverage")) {
      return {};
    }
  }
  const auto position = std::ranges::find(shader.inputs, internal::VALUE_POSITION, &internal::Element::system_value);
  if (targets_end == 0 || position == shader.inputs.end()) return {};
  const uint32_t position_register = position->reg;

  std::vector<uint32_t>& tokens = shader.program.tokens;
  const uint32_t temp = (shader.temps_at != 0 ? tokens[shader.temps_at] : 0u);
  size_t surface_at = shader.first_instruction;
  std::vector<uint32_t> surface;
  if (own_depth) {
    // `div oDepth, a, b`, once and outside every block; the game goes on behind it and writes b's register again: the word is made right there.
    size_t depth_at = 0;
    int blocks = 0;
    for (size_t at = shader.first_instruction; at < tokens.size(); at += Length(tokens, at)) {
      const uint32_t opcode = tokens[at] & 0x7FF;
      if (opcode == OP_CUSTOMDATA) continue;
      if (opcode == OP_IF || opcode == OP_LOOP || opcode == OP_SWITCH) {
        ++blocks;
      } else if (opcode == OP_ENDIF || opcode == OP_ENDLOOP || opcode == OP_ENDSWITCH) {
        --blocks;
      } else if (opcode == OP_RET || opcode == OP_RETC) {
        if (depth_at == 0) return {};
      } else if (Length(tokens, at) > 1 && tokens[at + 1] == OUTPUT_DEPTH) {
        if (depth_at != 0 || blocks != 0) return {};
        depth_at = at;
      }
    }
    if (depth_at == 0 || tokens[depth_at] != (OP_DIV | (static_cast<uint32_t>(Length(tokens, depth_at)) << 24))) return {};
    const size_t depth_end = depth_at + Length(tokens, depth_at);
    Operand clip_z;
    Operand clip_w;
    if (ParseOperand(tokens, depth_at + 2, depth_end, &clip_z) == 0) return {};
    const size_t clip_w_at = depth_at + 2 + clip_z.length;
    if (ParseOperand(tokens, clip_w_at, depth_end, &clip_w) == 0 || clip_w_at + clip_w.length != depth_end) return {};
    // mov r.z, b
    surface = {OP_MOV | ((3u + static_cast<uint32_t>(clip_w.length)) << 24), internal::MaskedOperand(internal::OPERAND_TEMP, 0x4), temp};
    surface.insert(surface.end(), tokens.begin() + static_cast<std::ptrdiff_t>(clip_w_at), tokens.begin() + static_cast<std::ptrdiff_t>(depth_end));
    // div r.x, a, b; mov oDepth, r.x
    const std::array<uint32_t, 2> depth_temp = {internal::MaskedOperand(internal::OPERAND_TEMP, 0x1), temp};
    tokens[depth_at] += 1u << 24;
    tokens.erase(tokens.begin() + static_cast<std::ptrdiff_t>(depth_at + 1));
    tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(depth_at + 1), depth_temp.begin(), depth_temp.end());
    surface.insert(surface.end(), {OP_MOV | (4u << 24), OUTPUT_DEPTH, internal::ComponentOperand(internal::OPERAND_TEMP, 0), temp});
    surface_at = depth_end + 1;  // the div is a token longer
  } else {
    position->rw_mask |= 0xF;
    surface = {
        // mov r.z, v<position>.w; mov r.x, v<position>.z
        OP_MOV | (5u << 24), internal::MaskedOperand(internal::OPERAND_TEMP, 0x4), temp, internal::ComponentOperand(internal::OPERAND_INPUT, 3), position_register,
        OP_MOV | (5u << 24), internal::MaskedOperand(internal::OPERAND_TEMP, 0x1), temp, internal::ComponentOperand(internal::OPERAND_INPUT, 2), position_register};
  }
  surface.insert(surface.end(), {
      // lt r.y, r.x, l(1.0); or r.x, r.x, STANDING_WORD; and o7.x, r.x, r.y; mov o5.x, l(0)
      OP_LT | (7u << 24), internal::MaskedOperand(internal::OPERAND_TEMP, 0x2), temp, internal::ComponentOperand(internal::OPERAND_TEMP, 0), temp, IMMEDIATE_SCALAR, 0x3F800000u,
      OP_OR | (7u << 24), internal::MaskedOperand(internal::OPERAND_TEMP, 0x1), temp, internal::ComponentOperand(internal::OPERAND_TEMP, 0), temp, IMMEDIATE_SCALAR, STANDING_WORD,
      OP_AND | (7u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x1), MOTION_DEPTH_TARGET, internal::ComponentOperand(internal::OPERAND_TEMP, 0), temp,
      internal::ComponentOperand(internal::OPERAND_TEMP, 1), temp,
      OP_MOV | (5u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x1), FACE_TARGET, IMMEDIATE_SCALAR, 0u});
  // mov o7.y, r.z; mov o7.y, -r.z
  surface.insert(surface.end(), {OP_MOV | ((plant ? 6u : 5u) << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x2), MOTION_DEPTH_TARGET,
                                 internal::ComponentOperand(internal::OPERAND_TEMP, 2) | (plant ? 0x80000000u : 0u)});
  if (plant) {
    surface.push_back(1u | (1u << 6));  // the operand's modifier: negated
  }
  surface.push_back(temp);
  // From the back, so that the places found stay.
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(surface_at), surface.begin(), surface.end());
  if (shader.temps_at != 0) {
    tokens[shader.temps_at] = temp + 1;
  } else {
    tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(shader.first_instruction), {OP_DCL_TEMPS | (2u << 24), 1u});
  }
  internal::AddDeclarations(&tokens, OP_DCL_OUTPUT, OP_DCL_OUTPUT_SIV,
                            {OP_DCL_OUTPUT | (3u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x1), FACE_TARGET,
                             OP_DCL_OUTPUT | (3u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x3), MOTION_DEPTH_TARGET});
  if (!own_depth && !internal::ReadPosition(&tokens, position_register, 0xC)) return {};
  // The place takes SV_Position.w, never the depth the shader writes.
  if (!internal::WriteFace(&tokens, position_register, face_mark)) return {};
  tokens[1] = static_cast<uint32_t>(tokens.size());

  const internal::Element last = shader.outputs[targets_end - 1];
  shader.outputs.insert(shader.outputs.begin() + static_cast<std::ptrdiff_t>(targets_end),
                        {{.name = last.name, .index = FACE_TARGET, .system_value = last.system_value, .component_type = internal::TYPE_UINT, .reg = FACE_TARGET, .mask = 0x1, .rw_mask = 0xE},
                         {.name = last.name, .index = MOTION_DEPTH_TARGET, .system_value = last.system_value, .component_type = internal::TYPE_FLOAT, .reg = MOTION_DEPTH_TARGET,
                          .mask = 0x3, .rw_mask = 0xC}});
  return internal::ReplaceChunks(code, shader.program, shader.input_chunk, shader.output_chunk, shader.inputs, shader.outputs);
}

// Where a vertex shader of WH3 without an output for last frame's world position hands it on (AddPreviousPosition to AddVelocityTarget).
constexpr uint32_t LAST_PLACE_REGISTER = 12;
constexpr uint32_t LAST_PLACE_TEXCOORD = 6;

// WH3's velocity (twwarhammer3/object_motion.hpp), for a G-buffer pixel shader that writes none: as the game's own (ps 761079CC,
// fx_rigid's end), SV_Target3.xy from its previous world position (`last_register`, v1.xyz) and world position (`now_register`, v2.xyz), with
// `camera` at b0; 0 where the surface was behind last frame's camera (the game's own get that test from AddLastCameraTest). First thing, in
// temporaries of its own. And the flag byte in o2.w, literals or a marked model's computed one, with bit 4 ("this draw wrote its motion",
// ps D409F9B5) set and bit 16 ("no motion") clear. LAST_PLACE_REGISTER is added to its inputs. Empty: not patched (not the G-buffer's
// layout, a flag from anything else, interpolation not its own).
inline std::vector<uint8_t> AddVelocityTarget(std::span<const uint8_t> code, uint32_t last_register = 1, uint32_t now_register = 2) {
  constexpr uint32_t CAMERA_REGISTERS = 66;
  constexpr uint32_t TEMP = 0;
  constexpr uint32_t INPUT = 1;
  constexpr uint32_t OUTPUT = 2;
  constexpr uint32_t CONSTANT_BUFFER = 8;
  constexpr uint32_t VELOCITY = 3;
  constexpr uint32_t FLAG_OUTPUT = 2;
  Program program = Read(code);
  if (program.tokens.empty() || (program.tokens[0] >> 16) != 0) return {};
  const size_t input_chunk = internal::FindChunk(code, program, "ISGN");
  const size_t output_chunk = internal::FindChunk(code, program, "OSGN");
  if (input_chunk == program.offsets.size() || output_chunk == program.offsets.size()) return {};
  std::vector<internal::Element> inputs;
  std::vector<internal::Element> outputs;
  if (!internal::ReadElements(code, program, input_chunk, &inputs) || !internal::ReadElements(code, program, output_chunk, &outputs)) return {};
  const std::array<uint32_t, 2> places = {last_register, now_register};
  for (const uint32_t reg : places) {
    const auto input = std::ranges::find(inputs, reg, &internal::Element::reg);
    if (input == inputs.end() && reg == LAST_PLACE_REGISTER) {
      inputs.push_back({.name = "TEXCOORD", .index = LAST_PLACE_TEXCOORD, .component_type = 3, .reg = reg, .mask = 0x7, .rw_mask = 0x7});
      continue;
    }
    if (input == inputs.end() || (input->mask & 0x7) != 0x7 || input->system_value != 0) return {};
    input->rw_mask |= 0x7;
  }
  if (std::ranges::find(outputs, VELOCITY, &internal::Element::reg) != outputs.end()) return {};
  const auto flag_output = std::ranges::find(outputs, FLAG_OUTPUT, &internal::Element::reg);
  if (flag_output == outputs.end()) return {};
  const auto outputs_above = std::ranges::find_if(outputs, [&](const internal::Element& output) { return output.reg > VELOCITY; });
  outputs.insert(outputs_above, internal::Element{.name = "SV_Target", .index = VELOCITY, .system_value = flag_output->system_value, .component_type = 3, .reg = VELOCITY, .mask = 0x3, .rw_mask = 0xC});

  std::vector<uint32_t>& tokens = program.tokens;
  size_t temps_at = 0;
  const size_t first_instruction = internal::FirstInstruction(tokens, &temps_at);
  if (first_instruction == 0) return {};

  // Its declarations: the camera's whole range, both places linear.
  bool camera_declared = false;
  std::array<bool, 2> input_declared = {};
  for (size_t at = 2; at < first_instruction; at += Length(tokens, at)) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    Operand operand;
    if (opcode == OP_DCL_CONSTANT_BUFFER) {
      if (ParseOperand(tokens, at + 1, at + Length(tokens, at), &operand) != 0 && operand.index[0] == 0) {
        camera_declared = true;
        // The size is the operand's second index, right after the token.
        if (tokens[at + 3] < CAMERA_REGISTERS) tokens[at + 3] = CAMERA_REGISTERS;
      }
    } else if (opcode == OP_DCL_INPUT_PS) {
      if (ParseOperand(tokens, at + 1, at + Length(tokens, at), &operand) == 0) return {};
      const auto place = static_cast<size_t>(std::ranges::find(places, operand.index[0]) - places.begin());
      if (place == places.size()) continue;
      const uint32_t interpolation = (tokens[at] >> 11) & 0xF;
      if (interpolation != 2 && interpolation != 3) return {};  // linear, linear centroid
      if (input_declared[place]) return {};
      input_declared[place] = true;
      tokens[at + 1] |= 0x7u << 4;
    }
  }
  if (!camera_declared) return {};

  const auto masked = [](uint32_t type, uint32_t mask) { return 2u | (mask << 4) | (type << 12) | (1u << 20); };
  const auto swizzled = [](uint32_t type, uint32_t x, uint32_t y, uint32_t z, uint32_t w) {
    return 2u | (1u << 2) | ((x | (y << 2) | (z << 4) | (w << 6)) << 4) | (type << 12) | (1u << 20);
  };
  const uint32_t r0 = (temps_at != 0 ? tokens[temps_at] : 0u);
  const uint32_t r1 = r0 + 1;
  const uint32_t r2 = r0 + 2;

  // The flag.
  bool flag_written = false;
  size_t instruction_before = first_instruction;
  for (size_t at = first_instruction; at < tokens.size();) {
    const size_t length = Length(tokens, at);
    if (length == 0) return {};
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode != OP_CUSTOMDATA) {
      const size_t end = at + length;
      size_t next = internal::FirstOperand(tokens, at);
      Operand destination;
      const bool has_destination = next < end && ParseOperand(tokens, next, end, &destination) != 0;
      if (has_destination && destination.type == OUTPUT && destination.index[0] == FLAG_OUTPUT && destination.mode == 0 && ((destination.select >> 3) & 1) != 0) {
        next += destination.length;
        if (opcode == OP_MUL) {
          // Computed: utof r#, <the byte>; mul o2.w, r#, l(1/255). The byte's bits are set between the two, in r0 (its use for the velocity is over).
          constexpr uint32_t ONE_255TH = 0x3B808081u;
          Operand value;
          Operand share;
          Operand converted;
          Operand byte;
          if ((tokens[instruction_before] & 0x7FF) != OP_UTOF || ParseOperand(tokens, next, end, &value) == 0
              || ParseOperand(tokens, next + value.length, end, &share) == 0
              || ParseOperand(tokens, internal::FirstOperand(tokens, instruction_before), at, &converted) == 0
              || ParseOperand(tokens, converted.at + converted.length, at, &byte) == 0) {
            return {};
          }
          const uint32_t component = (value.mode == 1 ? value.select >> 6 : value.select) & 3;
          if (value.type != TEMP || value.modified || share.type != OPERAND_IMMEDIATE || share.values[3] != ONE_255TH || converted.type != TEMP
              || converted.index[0] != value.index[0] || converted.select != 1u << component || byte.type != TEMP || byte.length != 2) {
            return {};
          }
          const std::array<uint32_t, 14> bits = {
              OP_AND | (7u << 24), masked(TEMP, converted.select), r0, tokens[byte.at], tokens[byte.at + 1], IMMEDIATE_SCALAR, ~16u,
              OP_OR | (7u << 24), masked(TEMP, converted.select), r0, swizzled(TEMP, 0, 1, 2, 3), r0, IMMEDIATE_SCALAR, 4u,
          };
          tokens[byte.at] = swizzled(TEMP, 0, 1, 2, 3);
          tokens[byte.at + 1] = r0;
          tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(instruction_before), bits.begin(), bits.end());
          at += bits.size();
          next = end;
        } else if (opcode != OP_MOV && opcode != OP_MOVC) {
          return {};
        }
        // movc's condition: its first source, not a value.
        if (opcode == OP_MOVC) {
          Operand condition;
          if (ParseOperand(tokens, next, end, &condition) == 0) return {};
          next += condition.length;
        }
        while (next < end) {
          Operand source;
          if (ParseOperand(tokens, next, end, &source) == 0 || source.type != OPERAND_IMMEDIATE) return {};
          // A scalar's value, or w of four: last either way.
          const size_t value_at = source.at + source.length - 1;
          float value = 0.f;
          std::memcpy(&value, &tokens[value_at], 4);
          const auto flag = static_cast<uint32_t>(value * 255.f + 0.5f);
          if (flag > 255) return {};
          const float flagged = static_cast<float>((flag | 4u) & ~16u) / 255.f;
          std::memcpy(&tokens[value_at], &flagged, 4);
          next += source.length;
        }
        flag_written = true;
      }
    }
    instruction_before = at;
    at += length;
  }
  if (!flag_written) return {};

  // cb0's register: two immediate indices.
  const auto camera = [](uint32_t x, uint32_t y, uint32_t z, uint32_t w) {
    return 2u | (1u << 2) | ((x | (y << 2) | (z << 4) | (w << 6)) << 4) | (CONSTANT_BUFFER << 12) | (2u << 20);
  };
  constexpr uint32_t NEGATED = 0x80000000u;
  constexpr uint32_t NEGATE = 1u | (1u << 6);
  constexpr uint32_t ONE_FLOAT = 0x3F800000u;
  std::vector<uint32_t> velocity = {OP_DCL_OUTPUT | (3u << 24), masked(OUTPUT, 0x3), VELOCITY};
  for (size_t place = 0; place < places.size(); ++place) {
    if (!input_declared[place]) {
      velocity.insert(velocity.end(), {OP_DCL_INPUT_PS | (2u << 11) | (3u << 24), masked(INPUT, 0x7), places[place]});
    }
  }
  if (temps_at != 0) {
    tokens[temps_at] = r0 + 3;
  } else {
    velocity.insert(velocity.end(), {OP_DCL_TEMPS | (2u << 24), 3u});
  }
  const auto dp4 = [&](uint32_t mask, uint32_t destination, uint32_t source, uint32_t row) {
    velocity.insert(velocity.end(), {OP_DP4 | (8u << 24), masked(TEMP, mask), destination, swizzled(TEMP, 0, 1, 2, 3), source, camera(0, 1, 2, 3), 0u, row});
  };
  // The game's order: this frame's clip without the jitter, last frame's without its jitter, their difference.
  const auto clip = [&](uint32_t input, uint32_t position, uint32_t into, uint32_t w_mask, uint32_t row_x, uint32_t row_w) {
    velocity.insert(velocity.end(), {OP_MOV | (5u << 24), masked(TEMP, 0x7), position, swizzled(INPUT, 0, 1, 2, 2), input});
    velocity.insert(velocity.end(), {OP_MOV | (5u << 24), masked(TEMP, 0x8), position, IMMEDIATE_SCALAR, ONE_FLOAT});
    dp4(0x1, into, position, row_x);
    dp4(0x2, into, position, row_x + 1);
    dp4(w_mask, r0, position, row_w);
  };
  clip(now_register, r0, r1, 0x1, 10, 13);
  // div r0.xy, r1.xyxx, r0.xxxx; add r0.xy, r0.xyxx, -cb0[64].yzyy
  velocity.insert(velocity.end(), {OP_DIV | (7u << 24), masked(TEMP, 0x3), r0, swizzled(TEMP, 0, 1, 0, 0), r1, swizzled(TEMP, 0, 0, 0, 0), r0});
  velocity.insert(velocity.end(), {OP_ADD | (9u << 24), masked(TEMP, 0x3), r0, swizzled(TEMP, 0, 1, 0, 0), r0, camera(1, 2, 1, 1) | NEGATED, NEGATE, 0u, 64u});
  clip(last_register, r1, r2, 0x4, 14, 17);
  // Behind or on last frame's camera plane (w <= 0): no motion, not a mirrored one [NV: Donut motion_vectors.hlsli:31, as AddMotionTargets].
  // lt r2.z, l(0.0), r0.z
  velocity.insert(velocity.end(), {OP_LT | (7u << 24), masked(TEMP, 0x4), r2, IMMEDIATE_SCALAR, 0u, swizzled(TEMP, 2, 2, 2, 2), r0});
  // div r0.zw, r2.xxxy, r0.zzzz; add r0.zw, r0.zzzw, -cb0[65].xxxy
  velocity.insert(velocity.end(), {OP_DIV | (7u << 24), masked(TEMP, 0xC), r0, swizzled(TEMP, 0, 0, 0, 1), r2, swizzled(TEMP, 2, 2, 2, 2), r0});
  velocity.insert(velocity.end(), {OP_ADD | (9u << 24), masked(TEMP, 0xC), r0, swizzled(TEMP, 2, 2, 2, 3), r0, camera(0, 0, 0, 1) | NEGATED, NEGATE, 0u, 65u});
  // add r0.xy, -r0.zwzz, r0.xyxx; and o3.xy, r0.xyxx, r2.zzzz
  velocity.insert(velocity.end(), {OP_ADD | (8u << 24), masked(TEMP, 0x3), r0, swizzled(TEMP, 2, 3, 2, 2) | NEGATED, NEGATE, r0, swizzled(TEMP, 0, 1, 0, 0), r0});
  velocity.insert(velocity.end(), {OP_AND | (7u << 24), masked(OUTPUT, 0x3), VELOCITY, swizzled(TEMP, 0, 1, 0, 0), r0, swizzled(TEMP, 2, 2, 2, 2), r2});
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(first_instruction), velocity.begin(), velocity.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return internal::ReplaceChunks(code, program, input_chunk, output_chunk, inputs, outputs);
}

// The game's own motion of WH3, 0 where the surface was behind or on last frame's camera plane, not a mirrored one [NV: Donut
// motion_vectors.hlsli:31, motion_vectors_ps.hlsl:60; DLSS guide 3.6.1.1]: its 327 velocity pixel shaders (SV_Target3.xy, from last
// frame's place) and its fill (ps D409F9B5: SV_Target0.xy, the camera's motion from the depth). All end alike: `dp4 r#.#, r#, cb0[17]`
// (last frame's w), `div` by it, one or more `add` / `mov`, `add o#.xy`. The test comes before the divide, which may write over w, and
// the output is masked by it, in a temporary of its own; every other instruction stays the game's. Empty: not patched (another form).
inline std::vector<uint8_t> AddLastCameraTest(std::span<const uint8_t> code) {
  constexpr uint32_t LAST_W_ROW = 17;  // camera's last view-projection, cb0[14] to [17]
  constexpr uint32_t TEMP = 0;
  constexpr uint32_t OUTPUT = 2;
  constexpr uint32_t CONSTANT_BUFFER = 8;
  constexpr uint32_t SATURATE = 1u << 13;
  constexpr uint32_t EVERY = 0x55;  // a swizzle of one component, times its number
  Program program = Read(code);
  std::vector<uint32_t>& tokens = program.tokens;
  if (tokens.empty() || (tokens[0] >> 16) != 0) return {};
  size_t temps_at = 0;
  const size_t first_instruction = internal::FirstInstruction(tokens, &temps_at);
  if (first_instruction == 0 || temps_at == 0) return {};

  size_t w_at = 0;
  size_t output_at = 0;
  Operand w;
  Operand output;
  for (size_t at = first_instruction; at < tokens.size(); at += Length(tokens, at)) {
    const size_t length = Length(tokens, at);
    if (length == 0) return {};
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode == OP_CUSTOMDATA || length == 1) {
      if (w_at != 0 && output_at == 0) return {};
      continue;
    }
    const size_t end = at + length;
    const size_t operands_at = internal::FirstOperand(tokens, at);
    Operand destination;
    if (operands_at >= end || ParseOperand(tokens, operands_at, end, &destination) == 0) return {};
    for (size_t next = operands_at; next < end;) {
      Operand operand;
      if (ParseOperand(tokens, next, end, &operand) == 0) return {};
      next += operand.length;
      if (operand.type != CONSTANT_BUFFER || operand.relative || operand.index[0] != 0 || operand.index[1] != LAST_W_ROW) continue;
      if (w_at != 0 || opcode != OP_DP4 || (tokens[at] & SATURATE) != 0 || destination.type != TEMP || !std::has_single_bit(destination.select)) return {};
      w_at = at;
      w = destination;
    }
    if (w_at == 0 || at == w_at) continue;
    if (output_at != 0) {
      if (destination.type == OUTPUT && destination.index[0] == output.index[0]) return {};
      continue;
    }
    if (at == w_at + Length(tokens, w_at)) {
      Operand dividend;
      Operand divisor;
      if (opcode != OP_DIV || destination.type != TEMP || ParseOperand(tokens, destination.at + destination.length, end, &dividend) == 0
          || ParseOperand(tokens, dividend.at + dividend.length, end, &divisor) == 0 || divisor.type != TEMP || divisor.modified
          || divisor.index[0] != w.index[0] || divisor.mode != 1 || divisor.select != EVERY * static_cast<uint32_t>(std::countr_zero(w.select))) {
        return {};
      }
      continue;
    }
    if (opcode != OP_ADD && opcode != OP_MOV) return {};
    if (destination.type == TEMP) continue;
    if (destination.type != OUTPUT || opcode != OP_ADD || (tokens[at] & SATURATE) != 0 || destination.mode != 0 || destination.select != 0x3) return {};
    output_at = at;
    output = destination;
  }
  if (output_at == 0) return {};

  const auto swizzled = [](uint32_t select) { return 2u | (1u << 2) | (select << 4) | (TEMP << 12) | (1u << 20); };
  const uint32_t added = tokens[temps_at]++;
  tokens[output.at] = internal::MaskedOperand(TEMP, 0x3);
  tokens[output.at + 1] = added;
  // and o#.xy, added.xyxx, added.zzzz, then before it, behind the dp4: lt added.z, l(0.0), w
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(output_at + Length(tokens, output_at)),
                {OP_AND | (7u << 24), internal::MaskedOperand(OUTPUT, 0x3), output.index[0], swizzled(0x04), added, swizzled(EVERY * 2), added});
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(w_at + Length(tokens, w_at)),
                {OP_LT | (7u << 24), internal::MaskedOperand(TEMP, 0x4), added, IMMEDIATE_SCALAR, 0u,
                 swizzled(EVERY * static_cast<uint32_t>(std::countr_zero(w.select))), w.index[0]});
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return Write(code, program);
}

// Where AddPreviousPosition's copy of the program finds last frame's rows and pose.
enum class PastPlacement : uint8_t {
  NONE,             // this frame's: the shader moves by the time alone
  INSTANCE_RECORD,  // the 184-byte record in t2 (first byte cb3[0].x): this frame's rows at +0, +16, +32 and pose (its first texel) at +96, last frame's
                    // at +48, +64, +80 and +180, as the game's own unit shader reads them (vs B8C567C3)
  INSTANCE_STREAM,  // the vertex stream: this frame's rows in POSITION1 to 3, last frame's in POSITION10 to 12 (vs 006F8ED8, 8EE34EC5)
};

// A WH3 G-buffer vertex shader without last frame's whole motion in o1.xyz (the pixel shader's previous world position): its whole program again
// before its `ret`, in temporaries of its own, its outputs into temporaries, with prev_time_in_sec for time_in_sec and last frame's rows
// (INSTANCE_RECORD: and pose; INSTANCE_STREAM); o1.xyz from that copy's o2.xyz [NV: Donut gbuffer_vs.hlsl:101-114, last frame's vertex x
// last frame's transform]. With
// INSTANCE_RECORD a shader that has no output for it (no TEXCOORD10; its place is o1) gets one, LAST_PLACE_REGISTER. Every other output stays the
// game's own bits. Empty: not patched (loops are fine; a second ret, calls, indexed temporaries or prev_time_in_sec already read aren't, nor a
// record read in another way or a stream without both frames' rows).
inline std::vector<uint8_t> AddPreviousPosition(std::span<const uint8_t> code, PastPlacement placement = PastPlacement::NONE) {
  constexpr uint32_t PREVIOUS = 1;
  constexpr uint32_t CURRENT = 2;
  Program program = Read(code);
  std::vector<uint32_t>& tokens = program.tokens;
  const auto [first_instruction, temps_at, ret_at] = internal::FindRepeatable(tokens);
  if (ret_at == 0) return {};

  const uint32_t temps = tokens[temps_at];
  const uint32_t outputs_at = 2 * temps;
  // time_in_sec (cb0[35].x) to prev_time_in_sec (.y); refused where it reads .y already.
  std::vector<uint32_t> copy = internal::Repeat(tokens, {first_instruction, temps_at, ret_at}, temps, outputs_at,
                                                [](std::vector<uint32_t>* moved, size_t at, const std::array<size_t, 2>& index_at) {
    if (index_at[0] == 0 || index_at[1] == 0 || (*moved)[index_at[0]] != 0 || (*moved)[index_at[1]] != 35) return true;
    const uint32_t token = (*moved)[at];
    const uint32_t mode = (token >> 2) & 3;
    uint32_t select = (token >> 4) & 0xFF;
    if (mode == 1) {
      for (uint32_t component = 0; component < 4; ++component) {
        const uint32_t read = (select >> (2 * component)) & 3;
        if (read == 1) return false;
        if (read == 0) select |= 1u << (2 * component);
      }
    } else if (mode == 2) {
      if ((select & 3) == 1) return false;
      if ((select & 3) == 0) select |= 1u;
    } else {
      return false;
    }
    (*moved)[at] = (token & ~(0xFFu << 4)) | (select << 4);
    return true;
  });
  if (copy.empty()) return {};
  const uint32_t all_temps = outputs_at + internal::OUTPUT_REGISTERS + (placement == PastPlacement::INSTANCE_RECORD ? 1u : 0u);
  if (placement == PastPlacement::INSTANCE_STREAM) {
    constexpr uint32_t ROWS = 3;
    constexpr uint32_t NOW_ROW = 1;    // POSITION1
    constexpr uint32_t LAST_ROW = 10;  // POSITION10
    const size_t input_chunk = internal::FindChunk(code, program, "ISGN");
    std::vector<internal::Element> inputs;
    if (input_chunk == program.offsets.size() || !internal::ReadElements(code, program, input_chunk, &inputs)) return {};
    const auto position = [&](uint32_t index) {
      return std::ranges::find_if(inputs, [&](const internal::Element& input) { return internal::Named(input, "position") && input.index == index; });
    };
    for (uint32_t row = 0; row < ROWS; ++row) {
      const auto now = position(NOW_ROW + row);
      const auto last = position(LAST_ROW + row);
      // Read whole, so the program declares it whole.
      if (now == inputs.end() || last == inputs.end() || last->rw_mask != 0xF) return {};
      size_t moved = 0;
      for (size_t at = 0; at < copy.size(); at += Length(copy, at)) {
        if ((copy[at] & 0x7FF) == OP_CUSTOMDATA) continue;
        const size_t end = at + Length(copy, at);
        for (size_t next = internal::FirstOperand(copy, at); next < end;) {
          Operand operand;
          if (ParseOperand(copy, next, end, &operand) == 0 || (operand.type == internal::OPERAND_INPUT && operand.relative)) return {};
          next += operand.length;
          if (operand.type != internal::OPERAND_INPUT || operand.index[0] != now->reg) continue;
          copy[next - 1] = last->reg;
          ++moved;
        }
      }
      if (moved == 0) return {};
    }
  }
  uint32_t last_output = PREVIOUS;
  uint32_t now_output = CURRENT;
  if (placement == PastPlacement::INSTANCE_RECORD) {
    constexpr uint32_t OPERAND_RESOURCE = 7;
    constexpr uint32_t OPERAND_CONSTANTS = 8;
    constexpr uint32_t RECORD_BYTES = 184;
    constexpr uint32_t RECORD_VIEW = 2;  // t2
    constexpr uint32_t RECORD_BYTE = 3;  // cb3[0].x
    constexpr uint32_t POSE_AT = 96;
    constexpr uint32_t UNKNOWN = 0xFFFFFFFFu;
    // What each component of the temporaries holds, followed through the copy up to its last load from the record: a byte of the record's address,
    // or the four bytes loaded from there.
    using Bytes = std::array<uint32_t, 4>;
    std::vector<Bytes> addresses(all_temps, Bytes{UNKNOWN, UNKNOWN, UNKNOWN, UNKNOWN});
    std::vector<Bytes> loaded = addresses;
    std::vector<uint32_t> first_address;  // its `imad`, the record's first byte
    size_t behind_loads = 0;
    bool loads_ended = false;
    for (size_t at = 0; at < copy.size(); at += Length(copy, at)) {
      const uint32_t opcode = copy[at] & 0x7FF;
      const size_t end = at + Length(copy, at);
      std::vector<Operand> operands;
      if (opcode == OP_IMAD || opcode == OP_IADD || opcode == OP_LD_RAW) {
        for (size_t next = internal::FirstOperand(copy, at); next < end; next += operands.back().length) {
          if (ParseOperand(copy, next, end, &operands.emplace_back()) == 0) return {};
        }
      }
      const bool to_temp = !operands.empty() && operands[0].type == internal::OPERAND_TEMP && operands[0].mode == 0 && operands[0].index[0] < all_temps;
      // The component a source gives the destination's component `part`.
      const auto part_of = [](const Operand& source, uint32_t part) { return (source.mode == 1 ? (source.select >> (2 * part)) & 3 : source.select & 3); };
      if (opcode == OP_IMAD && first_address.empty() && to_temp && operands.size() == 4 && operands[0].select == 0x1 && operands[1].type == OPERAND_IMMEDIATE
          && operands[1].values[0] == RECORD_BYTES && operands[2].type == internal::OPERAND_INPUT && operands[3].type == OPERAND_CONSTANTS
          && operands[3].index[0] == RECORD_BYTE && operands[3].index[1] == 0 && part_of(operands[3], 0) == 0) {
        first_address.assign(copy.begin() + static_cast<std::ptrdiff_t>(at), copy.begin() + static_cast<std::ptrdiff_t>(end));
        addresses[operands[0].index[0]][0] = 0;
        continue;
      }
      const bool from_record = opcode == OP_LD_RAW && operands.size() == 3 && operands[2].type == OPERAND_RESOURCE && operands[2].index[0] == RECORD_VIEW;
      const bool adds = opcode == OP_IADD && to_temp && operands.size() == 3 && operands[1].type == internal::OPERAND_TEMP && !operands[1].modified
                        && operands[2].type == OPERAND_IMMEDIATE;
      if (first_address.empty()) {
        if (from_record) return {};
        continue;
      }
      if (from_record) {
        // Between its loads only their addresses are made, so nothing has read what is loaded anew below.
        if (loads_ended || !to_temp || operands[1].type != internal::OPERAND_TEMP || operands[1].index[0] >= all_temps) return {};
        behind_loads = end;
      } else if (!adds) {
        loads_ended = true;
      }
      if (loads_ended) continue;
      const Bytes from = addresses[std::min(operands[1].index[0], all_temps - 1)];
      for (uint32_t part = 0; part < 4; ++part) {
        if (((operands[0].select >> part) & 1) == 0) continue;
        const uint32_t base = from[part_of(operands[1], (from_record ? 0 : part))];
        if (base == UNKNOWN) return {};
        addresses[operands[0].index[0]][part] = (from_record ? UNKNOWN : base + operands[2].values[part]);
        loaded[operands[0].index[0]][part] = (from_record ? base + (4 * part_of(operands[2], part)) : UNKNOWN);
      }
    }
    if (behind_loads == 0) return {};
    // Last frame's into the registers that took this frame's: the record's first byte again, imad r.x; iadd r.xyzw, r.xxxx, l(48, 64, 80, 180); the loads.
    const uint32_t address = all_temps - 1;
    std::vector<uint32_t> past = first_address;
    past[internal::FirstOperand(past, 0) + 1] = address;
    past.insert(past.end(), {OP_IADD | (10u << 24), internal::MaskedOperand(internal::OPERAND_TEMP, 0xF), address, 2u | (1u << 2) | (internal::OPERAND_TEMP << 12) | (1u << 20), address,
                             2u | (OPERAND_IMMEDIATE << 12), 48u, 64u, 80u, 180u});
    for (uint32_t row = 0; row < 4; ++row) {
      const bool pose = row == 3;
      uint32_t taken = 0;
      for (uint32_t reg = 0; reg < all_temps; ++reg) {
        for (uint32_t part = 0; part < 4; ++part) {
          const uint32_t byte = (pose ? POSE_AT : (16 * row) + (4 * part));
          if (loaded[reg][part] != byte) continue;
          ++taken;
          if (!pose && part != 0) {
            // One load takes the row whole.
            if (loaded[reg][0] != 16 * row) return {};
            continue;
          }
          constexpr uint32_t XYZW = 0xE4;
          past.insert(past.end(), {OP_LD_RAW | (7u << 24), internal::MaskedOperand(internal::OPERAND_TEMP, (pose ? 1u << part : 0xFu)), reg,
                                   internal::ComponentOperand(internal::OPERAND_TEMP, row), address,
                                   2u | (1u << 2) | ((pose ? 0u : XYZW) << 4) | (OPERAND_RESOURCE << 12) | (1u << 20), RECORD_VIEW});
        }
      }
      if (taken != (pose ? 1u : 4u)) return {};
    }
    copy.insert(copy.begin() + static_cast<std::ptrdiff_t>(behind_loads), past.begin(), past.end());
  }

  const size_t output_chunk = internal::FindChunk(code, program, "OSGN");
  std::vector<internal::Element> outputs;
  if (placement == PastPlacement::INSTANCE_RECORD) {
    if (output_chunk == program.offsets.size() || !internal::ReadElements(code, program, output_chunk, &outputs)) return {};
    const auto texcoord = [&](uint32_t index) {
      return std::ranges::find_if(outputs, [&](const internal::Element& output) { return internal::Named(output, "texcoord") && output.index == index; });
    };
    const auto last_place = texcoord(10);
    if (const auto place = texcoord(0); place == outputs.end() || place->reg != (last_place == outputs.end() ? PREVIOUS : CURRENT)) return {};
    if (last_place == outputs.end()) {
      const bool taken = std::ranges::any_of(outputs, [](const internal::Element& output) { return output.reg >= LAST_PLACE_REGISTER; });
      if (taken || texcoord(LAST_PLACE_TEXCOORD) != outputs.end()) return {};
      last_output = LAST_PLACE_REGISTER;
      now_output = PREVIOUS;
      outputs.push_back({.name = "TEXCOORD", .index = LAST_PLACE_TEXCOORD, .component_type = 3, .reg = LAST_PLACE_REGISTER, .mask = 0x7, .rw_mask = 0x8});
    } else if (last_place->reg != PREVIOUS) {
      return {};
    }
  }
  constexpr uint32_t DESTINATION_XYZ = 2u | (0x7u << 4) | (2u << 12) | (1u << 20);  // o#.xyz
  const uint32_t source_xyz = 2u | (1u << 2) | ((0u | (1u << 2) | (2u << 4) | (2u << 6)) << 4) | (0u << 12) | (1u << 20);  // r#.xyzz
  copy.insert(copy.end(), {OP_MOV | (5u << 24), DESTINATION_XYZ, last_output, source_xyz, outputs_at + now_output});
  tokens[temps_at] = all_temps;
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(ret_at), copy.begin(), copy.end());
  if (last_output == LAST_PLACE_REGISTER) {
    internal::AddDeclarations(&tokens, OP_DCL_OUTPUT, OP_DCL_OUTPUT_SIV, {OP_DCL_OUTPUT | (3u << 24), DESTINATION_XYZ, LAST_PLACE_REGISTER});
    tokens[1] = static_cast<uint32_t>(tokens.size());
    return internal::ReplaceChunks(code, program, program.offsets.size(), output_chunk, {}, outputs);
  }
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return Write(code, program);
}

// What a vertex shader of Unreal 4 reads for last frame's place (AddLastPlace): the View holds last frame's rows beside this frame's, a
// SpeedTree's wind buffer behind them.
struct LastPlace {
  struct Row {
    uint32_t now = 0;
    uint32_t last = 0;
  };
  uint32_t view_slot = 0;
  std::span<const Row> view_rows;  // every other row of the View stays
  uint32_t jitter_row = 0;         // the View's, in NDC: this frame's in xy, last frame's in zw
  std::optional<uint32_t> wind_slot;
};
// The first of last frame's rows in SpeedTree's wind buffer, behind this frame's 19 [Epic, FSpeedTreeUniformParameters: "Straight copy of the
// previous members for last frame's values"], and the buffer's length.
constexpr uint32_t WIND_LAST_ROWS = 19;
constexpr uint32_t WIND_ROWS = 2 * WIND_LAST_ROWS;

// A vertex shader of Unreal 4 made one that draws where its surface was: its whole program twice, as written and with last frame's rows, all of the
// game's outputs in temporaries. Its outputs: o0 (MOTION0) this frame's clip place and o1.xyw (MOTION1) last frame's, both without their jitter, and
// SV_Position (o2), the first run's as the game draws it [NV: Donut gbuffer_vs.hlsl:99-114, motion_vectors.hlsli:27-41; Epic's own velocity vertex
// shaders in both games read the same rows]. Empty: not patched (AddPreviousPosition's reasons; no whole SV_Position; the View or the wind read
// by an index).
inline std::vector<uint8_t> AddLastPlace(std::span<const uint8_t> code, const LastPlace& place) {
  constexpr uint32_t CONSTANTS = 8;
  constexpr uint32_t OP_DCL_OUTPUT_SGV = 102;
  constexpr uint32_t NOW = 0;
  constexpr uint32_t LAST = 1;
  constexpr uint32_t POSITION = 2;
  Program program = Read(code);
  const std::vector<uint32_t>& tokens = program.tokens;
  const internal::RepeatableProgram whole = internal::FindRepeatable(tokens);
  if (whole.ret_at == 0) return {};
  const size_t output_chunk = internal::FindChunk(code, program, "OSGN");
  std::vector<internal::Element> outputs;
  if (output_chunk == program.offsets.size() || !internal::ReadElements(code, program, output_chunk, &outputs)) return {};
  const auto position = std::ranges::find(outputs, internal::VALUE_POSITION, &internal::Element::system_value);
  if (position == outputs.end() || position->mask != 0xF) return {};

  const uint32_t temps = tokens[whole.temps_at];
  const uint32_t now_at = 2 * temps;
  const uint32_t last_at = now_at + internal::OUTPUT_REGISTERS;
  // The rows each buffer has to declare: those the copy reads, and the jitter's.
  uint32_t view_length = place.jitter_row + 1;
  uint32_t wind_length = 0;
  const std::vector<uint32_t> now = internal::Repeat(tokens, whole, 0, now_at, [](std::vector<uint32_t>*, size_t, const std::array<size_t, 2>&) { return true; });
  const std::vector<uint32_t> last = internal::Repeat(tokens, whole, temps, last_at, [&](std::vector<uint32_t>* moved, size_t, const std::array<size_t, 2>& index_at) {
    if (index_at[0] == 0) return false;
    const uint32_t slot = (*moved)[index_at[0]];
    const bool wind = slot == place.wind_slot;
    if (slot != place.view_slot && !wind) return true;
    if (index_at[1] == 0) return false;
    uint32_t& row = (*moved)[index_at[1]];
    if (wind) {
      row += WIND_LAST_ROWS;
      wind_length = std::max(wind_length, row + 1);
      return true;
    }
    const auto mapped = std::ranges::find(place.view_rows, row, &LastPlace::Row::now);
    if (mapped != place.view_rows.end()) {
      row = mapped->last;
      view_length = std::max(view_length, row + 1);
    }
    return true;
  });
  if (now.empty() || last.empty()) return {};

  std::vector<uint32_t> patched = {tokens[0], 0};
  bool outputs_declared = false;
  for (size_t at = 2; at < whole.first_instruction; at += Length(tokens, at)) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode == OP_DCL_OUTPUT || opcode == OP_DCL_OUTPUT_SGV || opcode == OP_DCL_OUTPUT_SIV) {
      if (outputs_declared) continue;
      outputs_declared = true;
      patched.insert(patched.end(), {OP_DCL_OUTPUT | (3u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0xF), NOW,
                                     OP_DCL_OUTPUT | (3u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0xB), LAST,
                                     OP_DCL_OUTPUT_SIV | (4u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0xF), POSITION, internal::VALUE_POSITION});
      continue;
    }
    const size_t declared_at = patched.size();
    patched.insert(patched.end(), tokens.begin() + static_cast<std::ptrdiff_t>(at), tokens.begin() + static_cast<std::ptrdiff_t>(at + Length(tokens, at)));
    if (opcode == OP_DCL_CONSTANT_BUFFER) {
      // Its opcode, operand, slot and length.
      const uint32_t slot = patched[declared_at + 2];
      uint32_t& length = patched[declared_at + 3];
      if (slot == place.view_slot) {
        length = std::max(length, view_length);
      } else if (slot == place.wind_slot) {
        length = std::max(length, wind_length);
      }
    } else if (opcode == OP_DCL_TEMPS) {
      patched[declared_at + 1] = last_at + internal::OUTPUT_REGISTERS;
    }
  }
  patched.insert(patched.end(), now.begin(), now.end());
  patched.insert(patched.end(), last.begin(), last.end());

  constexpr uint32_t XYZW = 0xE4;
  constexpr uint32_t WWWW = 0xFF;
  constexpr uint32_t ZWZW = 0xEE;
  constexpr uint32_t NEGATED = 1u | (1u << 6);  // an extended operand's modifier
  const auto swizzled = [](uint32_t type, uint32_t swizzle, uint32_t indices) { return 2u | (1u << 2) | (swizzle << 4) | (type << 12) | (indices << 20); };
  // mov to, from.xyzw; then mad to.xy, -jitter, from.wwww, from.xyzw.
  const auto place_without_jitter = [&](uint32_t to, uint32_t mask, uint32_t from, uint32_t jitter_parts) {
    patched.insert(patched.end(), {OP_MOV | (5u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, mask & 0xC), to,
                                   swizzled(internal::OPERAND_TEMP, XYZW, 1), from,
                                   OP_MAD | (11u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0x3), to,
                                   swizzled(CONSTANTS, jitter_parts, 2) | 0x80000000u, NEGATED, place.view_slot, place.jitter_row,
                                   swizzled(internal::OPERAND_TEMP, WWWW, 1), from, swizzled(internal::OPERAND_TEMP, XYZW, 1), from});
  };
  const uint32_t position_now = now_at + position->reg;
  const uint32_t position_last = last_at + position->reg;
  place_without_jitter(NOW, 0xF, position_now, XYZW);
  place_without_jitter(LAST, 0xB, position_last, ZWZW);
  patched.insert(patched.end(), {OP_MOV | (5u << 24), internal::MaskedOperand(internal::OPERAND_OUTPUT, 0xF), POSITION,
                                 swizzled(internal::OPERAND_TEMP, XYZW, 1), position_now, OP_RET | (1u << 24)});
  patched[1] = static_cast<uint32_t>(patched.size());
  program.tokens = std::move(patched);
  return internal::ReplaceChunks(code, program, program.offsets.size(), output_chunk, {},
                                 {{.name = "MOTION", .index = 0, .component_type = internal::TYPE_FLOAT, .reg = NOW, .mask = 0xF},
                                  {.name = "MOTION", .index = 1, .component_type = internal::TYPE_FLOAT, .reg = LAST, .mask = 0xB, .rw_mask = 0x4},
                                  {.name = "SV_Position", .system_value = internal::VALUE_POSITION, .component_type = internal::TYPE_FLOAT, .reg = POSITION, .mask = 0xF}});
}

}  // namespace twattila::dxbc
