/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "./dxbc.hpp"

// How a scene draw's pixel shader cuts its surface, for the rays (rt_core SceneCoverage, the hosts whose scene shaders are too
// many to list).
//
// NVIDIA's form: a surface is opaque unless its material is alpha tested; an alpha-tested one is cut by its first texture's alpha at
// the vertices' texture coordinates times the texture transform (dxvk-remix src/dxvk/rtx_render/rtx_instance_manager.cpp:838-869 and
// :1032, src/d3d9/d3d9_rtx.cpp:1202-1244, rtx/pass/opacity_micromap/bake_opacity_micromap.comp.slang:84-90; RTXPT
// Rtxpt/Materials/MaterialsBaker.cpp:718), before any parallax shift (rtx/algorithm/visibility.slangh:161). A fade between opaque and
// gone does not cut it (rtx_options.h:952: enableAlphaBlendDissolve, off by default).
// [OURS: where the alpha test, its texture and the transform come from. NVIDIA reads them from the material or from D3D9's alpha test
// state and texture stages; D3D11 has neither, the test is code in the pixel shader. So each discard is followed back through the code.]
namespace twattila::rt_scene {

// Numbers a pixel shader works out from the constants the game sets at the draw: not values, but the steps for rt_steps.hlsli to take.
struct MaskSteps {
  static constexpr size_t MAX_REGISTERS = 6;
  static constexpr size_t MAX_STEPS = 40;
  // The steps' operations, rt_steps.hlsli's numbers.
  enum class Operation : uint8_t {
    NUMBER,
    CONSTANT,  // component `left` % 4 of register `left` / 4
    ADD,
    MULTIPLY,
    DIVIDE,
    MINIMUM,
    MAXIMUM,
    FRACTION,
    ROUND_EVEN,
    ROUND_DOWN,
    SINE,
    COSINE,
  };
  // `left` and `right`: earlier steps.
  struct Step {
    Operation operation = Operation::NUMBER;
    uint8_t left = 0;
    uint8_t right = 0;
    uint32_t number = 0;  // a float's bits
    bool operator==(const Step&) const = default;
  };
  // A pixel shader constant buffer's register.
  struct Register {
    UINT slot = 0;
    UINT index = 0;
    bool operator==(const Register&) const = default;
  };
  std::vector<Register> registers;
  std::vector<Step> steps;
  bool operator==(const MaskSteps&) const = default;
};

// A mask's UV as its pixel shader makes it of an input's two components, NVIDIA's texture transform (dxvk-remix: the surface's
// textureTransform, a matrix): u' and v' each `factor x u + factor x v + offset`. No steps: the UV as it comes.
struct MaskTransform : MaskSteps {
  // The steps that give u's factor for u', v's for u', the offset; the same for v'.
  std::array<uint8_t, 6> matrix = {};
  bool operator==(const MaskTransform&) const = default;
};

// A mask's cut-off as its pixel shader tests it (RTXPT: the material's alphaCutoff): dropped where `factor x mask + offset` is below 0.
// No steps: not known (no straight line of the mask, or against what a vertex carries).
struct MaskLimit : MaskSteps {
  uint8_t factor = 0;  // the steps that give them
  uint8_t offset = 0;
  bool operator==(const MaskLimit&) const = default;
};
// The limit of a mask kept from `cutoff` on (a game's table, or a constant it knows on the CPU).
inline MaskLimit LimitAt(float cutoff) {
  MaskLimit limit;
  limit.steps = {{.number = std::bit_cast<uint32_t>(1.f)}, {.number = std::bit_cast<uint32_t>(-cutoff)}};
  limit.offset = 1;
  return limit;
}

namespace internal {

enum class Coverage : uint8_t {
  SOLID,     // no discard, or only fades and tests against no texture
  MASKED,    // cut by one channel of a texture
  LEFT_OUT,  // cut by a texture at a UV that could not be followed, or an effect
};
struct PixelCoverage {
  Coverage coverage = Coverage::SOLID;
  // MASKED: the texture, its channel, and the input its UV is made of (from `uv_component` on: that one and the next).
  UINT mask_slot = 0;
  UINT mask_channel = 3;
  std::string uv_semantic;
  UINT uv_index = 0;
  UINT uv_component = 0;
  MaskTransform transform;
  MaskLimit limit;
};

inline PixelCoverage ClassifyCoverage(std::span<const uint8_t> code) {
  constexpr uint32_t OPERAND_TEMP = 0, OPERAND_INPUT = 1, OPERAND_INDEXABLE_TEMP = 3, OPERAND_RESOURCE = 7, OPERAND_CONSTANT_BUFFER = 8;
  constexpr uint32_t VALUE_POSITION = 1;
  constexpr uint32_t TEXTURE_2D = 3, TEXTURE_2D_ARRAY = 8;
  constexpr uint32_t INTERPOLATION_CONSTANT = 1;
  constexpr uint32_t MAX_TEMPS = 4096;
  constexpr size_t MAX_READS = 256;
  constexpr uint32_t ALPHA = 3;
  // What a UV's constants are worked out with besides add, mul and mad.
  constexpr std::pair<uint32_t, MaskTransform::Operation> CONSTANT_OPERATIONS[] = {
      {dxbc::OP_DIV, MaskTransform::Operation::DIVIDE},
      {dxbc::OP_MIN, MaskTransform::Operation::MINIMUM},
      {dxbc::OP_MAX, MaskTransform::Operation::MAXIMUM},
      {dxbc::OP_FRC, MaskTransform::Operation::FRACTION},
      {dxbc::OP_ROUND_NE, MaskTransform::Operation::ROUND_EVEN},
      {dxbc::OP_ROUND_NI, MaskTransform::Operation::ROUND_DOWN},
      {dxbc::OP_SINCOS, MaskTransform::Operation::SINE},
  };
  constexpr uint32_t CUT_TO_STEPS[] = {dxbc::OP_FRC, dxbc::OP_FTOI, dxbc::OP_FTOU, dxbc::OP_ROUND_NE, dxbc::OP_ROUND_NI};

  const dxbc::Program program = dxbc::Read(code);
  const auto& tokens = program.tokens;
  if (tokens.empty()) return {.coverage = Coverage::LEFT_OUT};
  // Most shaders have no discard: nothing to follow.
  bool discards = false;
  std::bitset<D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> flat;     // the slots of 2D textures: no other is a mask
  std::bitset<D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> layered;  // and of their arrays: masks the atlas can't take, left out
  uint64_t place_registers = 0;  // the inputs that say where the pixel is, not where on the surface: its position, what a triangle has once
  for (size_t at = 2; at < tokens.size() && !discards;) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {.coverage = Coverage::LEFT_OUT};
    discards = (tokens[at] & 0x7FF) == dxbc::OP_DISCARD;
    if ((tokens[at] & 0x7FF) == dxbc::OP_DCL_RESOURCE && length > 2 && tokens[at + 2] < flat.size()) {
      const uint32_t dimension = (tokens[at] >> 11) & 0x1F;
      flat[tokens[at + 2]] = dimension == TEXTURE_2D;
      layered[tokens[at + 2]] = dimension == TEXTURE_2D_ARRAY;
    }
    if ((tokens[at] & 0x7FF) == dxbc::OP_DCL_INPUT_PS && ((tokens[at] >> 11) & 0xF) == INTERPOLATION_CONSTANT && length > 2) {
      place_registers |= 1ull << (tokens[at + 2] & 63);
    }
    at += length;
  }
  if (!discards) return {};

  // What the shader works out from numbers and constants alone, each expression once: MaskTransform's steps, a constant's as slot << 16
  // | register << 2 | component. The first two are 0 and 1.
  using Operation = MaskTransform::Operation;
  struct Expression {
    Operation operation = Operation::NUMBER;
    uint32_t left = 0;
    uint32_t right = 0;
    auto operator<=>(const Expression&) const = default;
  };
  constexpr uint32_t ZERO = 0, ONE = 1;
  std::vector<Expression> expressions;
  std::map<Expression, uint32_t> known_expressions;
  const auto express = [&](Operation operation, uint32_t left, uint32_t right = 0) {
    if (operation == Operation::ADD && (left == ZERO || right == ZERO)) return (left == ZERO) ? right : left;
    if (operation == Operation::MULTIPLY && (left == ZERO || right == ZERO)) return ZERO;
    if (operation == Operation::MULTIPLY && (left == ONE || right == ONE)) return (left == ONE) ? right : left;
    Expression expression = {.operation = operation, .left = left, .right = right};
    if ((operation == Operation::ADD || operation == Operation::MULTIPLY || operation == Operation::DIVIDE)
        && expressions[left].operation == Operation::NUMBER && expressions[right].operation == Operation::NUMBER) {
      const float first = std::bit_cast<float>(expressions[left].left);
      const float second = std::bit_cast<float>(expressions[right].left);
      const float number = (operation == Operation::ADD) ? (first + second) : ((operation == Operation::MULTIPLY) ? (first * second) : (first / second));
      expression = {.left = std::bit_cast<uint32_t>(number)};
    }
    const auto [known, added] = known_expressions.try_emplace(expression, static_cast<uint32_t>(expressions.size()));
    if (added) {
      expressions.push_back(expression);
    }
    return known->second;
  };
  for (const float number : {0.f, 1.f}) express(Operation::NUMBER, std::bit_cast<uint32_t>(number));

  // One component of a value: a sum of at most two inputs (register x 4 + component, -1: none; the lower first), each times an
  // expression, and an expression.
  struct Affine {
    bool known = false;
    std::array<int, 2> inputs = {-1, -1};
    std::array<uint32_t, 2> factors = {};
    uint32_t offset = 0;
    bool operator==(const Affine&) const = default;
    [[nodiscard]] bool Constant() const { return known && inputs[0] < 0; }
    [[nodiscard]] bool Moving() const { return known && inputs[0] >= 0; }
  };
  struct Value {
    bool written = false;
    Affine affine;
    Affine level;                  // the same with the texture reads as inputs: how a mask's value is tested
    uint64_t inputs = 0;           // the input registers it depends on
    uint64_t scaled_by = 0;        // those of them a texture's value was multiplied by
    bool constants = false;        // whether it depends on a constant buffer
    bool projected = false;        // or on an input divided by its own w: a place on the screen
    bool stepped = false;          // or on a changing value cut to steps: one of a sheet's cells
    std::bitset<MAX_READS> masks;  // the texture reads (`reads`) it depends on
    std::bitset<MAX_READS> fades;  // those of them met by a changing threshold
    std::bitset<MAX_READS> effects;  // and those by one its vertices carry, on every path
    bool operator==(const Value&) const = default;
  };
  // A texture channel read at one instruction.
  struct Read {
    uint32_t slot = 0;
    uint32_t channel = 0;
    std::array<Value, 2> uv;
  };
  std::map<std::pair<size_t, uint32_t>, size_t> read_places;
  std::vector<Read> reads;

  dxbc::SignatureElement position;
  dxbc::FindSignatureElement(code, program, "ISGN", [&](const dxbc::SignatureElement& element, uint32_t found) {
    if (element.system_value == VALUE_POSITION) {
      place_registers |= 1ull << (found & 63);
    }
    return false;
  }, &position);

  size_t temps_at = 0;
  const size_t start = dxbc::internal::FirstInstruction(tokens, &temps_at);
  if (start == 0 || (temps_at != 0 && tokens[temps_at] > MAX_TEMPS)) return {.coverage = Coverage::LEFT_OUT};
  using Temps = std::vector<std::array<Value, 4>>;
  Temps temps(temps_at == 0 ? 0 : tokens[temps_at]);
  Value indexable;  // every indexable temporary as one

  // An open branch, loop or switch: what its condition reads, and for an `if` the temporaries as they were before it and after its first
  // part.
  struct Block {
    std::bitset<MAX_READS> condition;
    bool branch = false;
    Temps before;
    std::optional<Temps> first_part;
  };
  std::vector<Block> blocks;
  size_t joining = 0;  // open loops and switches: a write joins what was there
  size_t outer_loop = 0;
  size_t outer_loop_blocks = 0;
  bool changed = false;
  std::bitset<MAX_READS> cut_by;
  std::bitset<MAX_READS> cut_by_fades;
  std::bitset<MAX_READS> cut_by_effects;
  std::vector<Affine> limits;  // each discard's level

  // Whether two levels are the same line of the same texture's channel (read in both parts of an `if`).
  const auto same_line = [&](const Affine& left, const Affine& right) {
    return left.Moving() && right.Moving() && left.inputs[1] < 0 && right.inputs[1] < 0 && left.factors[0] == right.factors[0] && left.offset == right.offset
           && reads[left.inputs[0]].slot == reads[right.inputs[0]].slot && reads[left.inputs[0]].channel == reads[right.inputs[0]].channel;
  };
  const auto join = [&](const Value& left, const Value& right) {
    if (!left.written) return right;
    if (!right.written) return left;
    Value joined = left;
    joined.inputs |= right.inputs;
    joined.scaled_by |= right.scaled_by;
    joined.constants = left.constants || right.constants;
    joined.projected = left.projected || right.projected;
    joined.stepped = left.stepped || right.stepped;
    joined.masks |= right.masks;
    joined.fades |= right.fades;
    joined.effects |= right.effects;
    if (left.affine != right.affine) {
      joined.affine = {};
    }
    if (left.level != right.level && !same_line(left.level, right.level)) {
      joined.level = {};
    }
    return joined;
  };
  const auto affine_product = [&](const Affine& left, const Affine& right) -> Affine {
    if (!left.known || !right.known || (left.Moving() && right.Moving())) return {};
    Affine product = left.Moving() ? left : right;
    const uint32_t factor = left.Moving() ? right.offset : left.offset;
    for (size_t term = 0; term < 2 && product.inputs[term] >= 0; ++term) product.factors[term] = express(Operation::MULTIPLY, product.factors[term], factor);
    product.offset = express(Operation::MULTIPLY, product.offset, factor);
    return product;
  };
  const auto affine_sum = [&](const Affine& left, const Affine& right) -> Affine {
    if (!left.known || !right.known) return {};
    Affine sum = {.known = true, .offset = express(Operation::ADD, left.offset, right.offset)};
    size_t terms = 0;
    size_t first = 0;
    size_t second = 0;
    while (true) {
      const int from_left = (first < 2) ? left.inputs[first] : -1;
      const int from_right = (second < 2) ? right.inputs[second] : -1;
      if (from_left < 0 && from_right < 0) return sum;
      if (terms == 2) return {};
      const bool take_left = from_left >= 0 && (from_right < 0 || from_left <= from_right);
      const bool take_right = from_right >= 0 && (from_left < 0 || from_right <= from_left);
      sum.inputs[terms] = take_left ? from_left : from_right;
      sum.factors[terms] = express(Operation::ADD, take_left ? left.factors[first] : ZERO, take_right ? right.factors[second] : ZERO);
      ++terms;
      first += take_left ? 1 : 0;
      second += take_right ? 1 : 0;
    }
  };
  const auto product = [&](const Value& left, const Value& right) {
    Value value = join(left, right);
    value.affine = affine_product(left.affine, right.affine);
    value.level = affine_product(left.level, right.level);
    // An opacity, a dither, a dissolve with its noise on a mask: its cut-off at their whole (NVIDIA's: a fade does not cut).
    for (const auto& [mask, fade] : {std::pair{&left, &right}, std::pair{&right, &left}}) {
      if (value.level.known || !mask->level.Moving()) continue;
      if (fade->masks.none() || ((fade->masks & ~fade->fades).none() && (mask->masks & ~mask->fades).any())) {
        value.level = mask->level;
      }
    }
    if (left.masks.any() != right.masks.any()) {
      value.scaled_by |= (left.masks.any() ? right : left).inputs;
    }
    return value;
  };
  const auto sum = [&](const Value& left, const Value& right) {
    Value value = join(left, right);
    value.affine = affine_sum(left.affine, right.affine);
    value.level = affine_sum(left.level, right.level);
    // A texture's value against something else that changes over the surface or by a constant buffer (a dissolve's or a
    // see-through hole's threshold), not against a number, nor in a blend (`a x (1 - b) + b`).
    for (const auto& [texture, threshold] : {std::pair{&left, &right}, std::pair{&right, &left}}) {
      if (texture->masks.any() && threshold->masks.none() && (threshold->constants || (threshold->inputs & ~texture->scaled_by) != 0)) {
        value.fades |= texture->masks;
        if ((threshold->inputs & ~texture->inputs & ~place_registers) != 0) {
          value.effects |= texture->masks;
        }
      }
    }
    // A UV shifted by what is no number and no constant (parallax: along the view, as far as a height map says; step by step along a
    // view that is an input as it comes): the UV before the shift, NVIDIA's form for the mask of such a surface. Not by a cell of a
    // sheet its particle picks. [OURS: by a place the object has once, read from the instances' buffer (Expeditions: one of ten places
    // of a leaf texture that repeats): the texture's first place, no transform holds an instance's own.]
    if (joining != 0 && left.affine.Moving() && right.affine.Moving() && left.affine.inputs[0] / 4 != right.affine.inputs[0] / 4
        && (left.affine.factors[0] == ONE) != (right.affine.factors[0] == ONE)) {
      value.affine = (left.affine.factors[0] == ONE) ? left.affine : right.affine;
    }
    if (left.affine.Moving() != right.affine.Moving() && !value.affine.known) {
      const Value& base = left.affine.Moving() ? left : right;
      const Value& shift = left.affine.Moving() ? right : left;
      const uint64_t others = shift.inputs & ~(1ull << ((base.affine.inputs[0] / 4) & 63));
      if (shift.masks.any() || (others != 0 && (!shift.stepped || (others & ~place_registers) == 0))) {
        value.affine = base.affine;
      }
    }
    return value;
  };

  bool malformed = false;
  const auto read = [&](const dxbc::Operand& operand, uint32_t component) {
    const uint32_t from = (operand.mode == 1) ? ((operand.select >> (2 * component)) & 3) : ((operand.mode == 2) ? (operand.select & 3) : component);
    Value value = {.written = true};
    switch (operand.type) {
      case OPERAND_TEMP:
        if (operand.index[0] >= temps.size()) {
          malformed = true;
          return value;
        }
        value = temps[operand.index[0]][from];
        value.written = true;
        break;
      case OPERAND_INDEXABLE_TEMP:
        value = indexable;
        value.written = true;
        value.affine = {};
        break;
      case OPERAND_INPUT:
        value.inputs = operand.relative ? UINT64_MAX : (1ull << (operand.index[0] & 63));
        if (!operand.relative) {
          value.affine = {.known = true, .inputs = {static_cast<int>((operand.index[0] * 4) + from), -1}, .factors = {ONE, ZERO}};
        }
        break;
      case OPERAND_CONSTANT_BUFFER:
        value.constants = true;
        if (!operand.relative && operand.index[1] < 0x4000) {
          value.affine = {.known = true, .offset = express(Operation::CONSTANT, (operand.index[0] << 16) | (operand.index[1] << 2) | from)};
        }
        break;
      case dxbc::OPERAND_IMMEDIATE:
        value.affine = {.known = true, .offset = express(Operation::NUMBER, operand.values[from])};
        break;
      default:
        break;
    }
    if (operand.type == OPERAND_CONSTANT_BUFFER || operand.type == dxbc::OPERAND_IMMEDIATE) {
      value.level = value.affine;
    }
    if (operand.negated) {
      const Affine minus = {.known = true, .offset = express(Operation::NUMBER, std::bit_cast<uint32_t>(-1.f))};
      value.affine = affine_product(value.affine, minus);
      value.level = affine_product(value.level, minus);
    } else if (operand.modified) {
      value.affine = {};
      value.level = {};
    }
    return value;
  };

  for (size_t at = start; at < tokens.size();) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {.coverage = Coverage::LEFT_OUT};
    const size_t end = at + length;
    if (opcode == dxbc::OP_CUSTOMDATA) {
      at = end;
      continue;
    }
    std::vector<dxbc::Operand> operands;
    for (size_t next = dxbc::internal::FirstOperand(tokens, at); next < end;) {
      dxbc::Operand operand;
      if (dxbc::ParseOperand(tokens, next, end, &operand) == 0) return {.coverage = Coverage::LEFT_OUT};
      next += operand.length;
      operands.push_back(operand);
    }

    std::bitset<MAX_READS> condition;
    for (const Block& block : blocks) condition |= block.condition;
    size_t destinations = 1;
    switch (opcode) {
      case dxbc::OP_DISCARD: {
        if (operands.empty()) return {.coverage = Coverage::LEFT_OUT};
        const Value tested = read(operands[0], 0);
        cut_by |= tested.masks | condition;
        cut_by_fades |= tested.fades;
        cut_by_effects |= tested.effects;
        if (tested.level.Moving() && tested.level.inputs[1] < 0) {
          // discard_z drops where the test is false.
          const uint32_t sign = express(Operation::NUMBER, std::bit_cast<uint32_t>(((tokens[at] >> 18) & 1) != 0 ? 1.f : -1.f));
          limits.push_back(affine_product(tested.level, {.known = true, .offset = sign}));
        }
        destinations = 0;
        break;
      }
      case dxbc::OP_IF: {
        if (operands.empty()) return {.coverage = Coverage::LEFT_OUT};
        blocks.push_back({.condition = read(operands[0], 0).masks, .branch = joining == 0});
        if (joining == 0) {
          blocks.back().before = temps;
        }
        destinations = 0;
        break;
      }
      case dxbc::OP_ELSE:
        if (blocks.empty()) return {.coverage = Coverage::LEFT_OUT};
        if (blocks.back().branch) {
          blocks.back().first_part = std::exchange(temps, blocks.back().before);
        }
        destinations = 0;
        break;
      case dxbc::OP_SWITCH:
      case dxbc::OP_LOOP:
        blocks.push_back({});
        if (opcode == dxbc::OP_SWITCH && !operands.empty()) {
          blocks.back().condition = read(operands[0], 0).masks;
        }
        if (opcode == dxbc::OP_LOOP && outer_loop == 0) {
          outer_loop = at;
          outer_loop_blocks = blocks.size();
          changed = false;
        }
        ++joining;
        destinations = 0;
        break;
      case dxbc::OP_BREAKC:
      case dxbc::OP_CONTINUEC:
        if (operands.empty() || blocks.empty()) return {.coverage = Coverage::LEFT_OUT};
        // What runs after it depends on it too.
        blocks.back().condition |= read(operands[0], 0).masks;
        destinations = 0;
        break;
      case dxbc::OP_ENDIF:
      case dxbc::OP_ENDSWITCH:
      case dxbc::OP_ENDLOOP: {
        if (blocks.empty()) return {.coverage = Coverage::LEFT_OUT};
        // The outermost loop again until its values stay (they only join: it ends).
        if (opcode == dxbc::OP_ENDLOOP && outer_loop != 0 && blocks.size() == outer_loop_blocks) {
          if (changed) {
            changed = false;
            at = outer_loop + dxbc::Length(tokens, outer_loop);
            continue;
          }
          outer_loop = 0;
        }
        Block block = std::move(blocks.back());
        blocks.pop_back();
        if (block.branch) {
          const Temps& other = block.first_part.has_value() ? *block.first_part : block.before;
          for (size_t temp = 0; temp < temps.size(); ++temp) {
            for (size_t component = 0; component < 4; ++component) {
              Value& value = temps[temp][component];
              if (value == other[temp][component]) continue;
              const auto effects = value.effects & other[temp][component].effects;
              value = join(value, other[temp][component]);
              value.masks |= block.condition;
              value.effects = effects;
            }
          }
        } else if (opcode != dxbc::OP_ENDIF) {
          --joining;
        }
        destinations = 0;
        break;
      }
      case dxbc::OP_BREAK:
      case dxbc::OP_CONTINUE:
      case dxbc::OP_CASE:
      case dxbc::OP_CALLC:
      case dxbc::OP_RETC:
        destinations = 0;
        break;
      case dxbc::OP_SINCOS:
      case dxbc::OP_UDIV:
      case dxbc::OP_UMUL:
      case dxbc::OP_IMUL:
      case dxbc::OP_SWAPC:
      case dxbc::OP_UADDC:
      case dxbc::OP_USUBB:
        destinations = 2;
        break;
      default:
        break;
    }
    if (malformed) return {.coverage = Coverage::LEFT_OUT};
    if (destinations == 0 || operands.size() <= destinations) {
      at = end;
      continue;
    }

    const std::span<const dxbc::Operand> sources = std::span(operands).subspan(destinations);
    std::array<Value, 4> results;
    const auto resource = std::ranges::find(sources, OPERAND_RESOURCE, &dxbc::Operand::type);
    if (resource != sources.end() || opcode == dxbc::OP_DP2 || opcode == dxbc::OP_DP3 || opcode == dxbc::OP_DP4) {
      const uint32_t components = (opcode == dxbc::OP_DP2) ? 2 : ((opcode == dxbc::OP_DP3) ? 3 : 4);
      Value value = {.written = true};
      for (const dxbc::Operand& source : sources) {
        for (uint32_t component = 0; component < components; ++component) value = join(value, read(source, component));
      }
      value.affine = {};
      value.level = {};
      if (resource == sources.end() && sources.size() == 2) {
        value.affine = {.known = true};
        for (uint32_t component = 0; component < components; ++component) {
          value.affine = affine_sum(value.affine, affine_product(read(sources[0], component).affine, read(sources[1], component).affine));
        }
      }
      results.fill(value);
      const bool sampled = opcode == dxbc::OP_SAMPLE || opcode == dxbc::OP_SAMPLE_L || opcode == dxbc::OP_SAMPLE_D || opcode == dxbc::OP_SAMPLE_B;
      if (resource != sources.end() && sampled && !resource->relative && resource->index[0] < flat.size()
          && (flat[resource->index[0]] || layered[resource->index[0]])) {
        const std::array<Value, 2> uv = {read(sources[0], 0), read(sources[0], 1)};
        // At the pixel's place (a dither's noise, a depth) or at one place: no mask.
        const uint64_t uv_inputs = uv[0].inputs | uv[1].inputs;
        if ((uv_inputs & ~place_registers) != 0 && !uv[0].projected && !uv[1].projected) {
          for (uint32_t component = 0; component < 4; ++component) {
            const uint32_t channel = (resource->select >> (2 * component)) & 3;
            const auto [place, added] = read_places.try_emplace({at, channel}, reads.size());
            if (added) {
              if (reads.size() == MAX_READS) return {.coverage = Coverage::LEFT_OUT};
              reads.push_back({.slot = resource->index[0], .channel = channel, .uv = uv});
            } else {
              Read& known = reads[place->second];
              known.uv = {join(known.uv[0], uv[0]), join(known.uv[1], uv[1])};
            }
            // What the UV was read from (a height map) is no mask of this one's.
            results[component].masks.reset();
            results[component].fades.reset();
            results[component].effects.reset();
            results[component].masks.set(place->second);
            results[component].level = {.known = true, .inputs = {static_cast<int>(place->second), -1}, .factors = {ONE, ZERO}};
          }
        }
      }
    } else {
      for (uint32_t component = 0; component < 4; ++component) {
        Value value = read(sources[0], component);
        for (const dxbc::Operand& source : sources.subspan(1)) value = join(value, read(source, component));
        const Affine first = read(sources[0], component).affine;
        const Affine second = (sources.size() == 2) ? read(sources[1], component).affine : Affine{};
        value.affine = {};
        value.level = {};
        // A constant's: a step of its own.
        const auto worked_out = std::ranges::find(CONSTANT_OPERATIONS, opcode, &std::pair<uint32_t, Operation>::first);
        if (worked_out != std::end(CONSTANT_OPERATIONS) && first.Constant() && (sources.size() == 1 || second.Constant())) {
          value.affine = {.known = true, .offset = express(worked_out->second, first.offset, second.offset)};
          value.level = value.affine;
        }
        if (sources.size() == 2) {
          const Affine left = read(sources[0], component).level;
          const Affine right = read(sources[1], component).level;
          if (opcode == dxbc::OP_LT || opcode == dxbc::OP_GE) {
            // What is below 0 where it is true.
            const Affine minus = {.known = true, .offset = express(Operation::NUMBER, std::bit_cast<uint32_t>(-1.f))};
            value.level = (opcode == dxbc::OP_LT) ? affine_sum(left, affine_product(right, minus)) : affine_sum(right, affine_product(left, minus));
          } else if ((opcode == dxbc::OP_MIN || opcode == dxbc::OP_MAX) && left.Moving() != right.Moving() && (left.Constant() || right.Constant())) {
            value.level = left.Moving() ? left : right;
          } else if (opcode == dxbc::OP_MIN && left.Moving() != right.Moving() && read(sources[left.Moving() ? 1 : 0], component).masks.none()) {
            // An opacity as its most.
            value.level = left.Moving() ? left : right;
          } else if (opcode == dxbc::OP_DIV && right.Constant()) {
            value.level = affine_product(left, {.known = true, .offset = express(Operation::DIVIDE, ONE, right.offset)});
          }
        }
        value.stepped = value.stepped || (std::ranges::find(CUT_TO_STEPS, opcode) != std::end(CUT_TO_STEPS) && !first.Constant());
        if (opcode == dxbc::OP_MOV) {
          value = read(sources[0], component);
        } else if (opcode == dxbc::OP_DIV && first.Moving() && second.Constant()) {
          value.affine = affine_product(first, {.known = true, .offset = express(Operation::DIVIDE, ONE, second.offset)});
        } else if (opcode == dxbc::OP_DIV && first.Moving() && second.Moving()) {
          value.projected = value.projected || first.inputs[0] / 4 == second.inputs[0] / 4;
        } else if (opcode == dxbc::OP_ADD && sources.size() == 2) {
          value = sum(read(sources[0], component), read(sources[1], component));
        } else if (opcode == dxbc::OP_MUL && sources.size() == 2) {
          value = product(read(sources[0], component), read(sources[1], component));
        } else if (opcode == dxbc::OP_MAD && sources.size() == 3) {
          value = sum(product(read(sources[0], component), read(sources[1], component)), read(sources[2], component));
        } else if (opcode == dxbc::OP_MOVC && sources.size() == 3) {
          const Value condition_value = read(sources[0], component);
          value = join(read(sources[1], component), read(sources[2], component));
          value.inputs |= condition_value.inputs;
          value.constants = value.constants || condition_value.constants;
          value.masks |= condition_value.masks;
          value.fades |= condition_value.fades;
          value.effects = read(sources[1], component).effects & read(sources[2], component).effects;
        }
        if (((tokens[at] >> 13) & 1) != 0) {
          value.affine = {};
        }
        results[component] = value;
      }
    }
    for (const dxbc::Operand& destination : std::span(operands).first(destinations)) {
      for (uint32_t component = 0; component < 4; ++component) {
        if (((destination.select >> component) & 1) == 0) continue;
        // The cosine is sincos' second.
        if (opcode == dxbc::OP_SINCOS && &destination == &operands[1] && results[component].affine.known) {
          results[component].affine.offset = express(Operation::COSINE, expressions[results[component].affine.offset].left);
        }
        if (destination.type == OPERAND_INDEXABLE_TEMP) {
          const Value joined = join(indexable, results[component]);
          changed = changed || joined != indexable;
          indexable = joined;
        } else if (destination.type == OPERAND_TEMP) {
          if (destination.index[0] >= temps.size()) return {.coverage = Coverage::LEFT_OUT};
          Value& temp = temps[destination.index[0]][component];
          Value written = results[component];
          if (joining != 0) {
            written.masks |= condition;
            written = join(temp, written);
          }
          changed = changed || written != temp;
          temp = written;
        }
      }
    }
    if (malformed) return {.coverage = Coverage::LEFT_OUT};
    at = end;
  }

  // The mask among the reads that cut: an alpha first, then the lowest slot (NVIDIA's: the first texture's alpha). A dissolve's or a
  // see-through hole's noise is none: alpha is never taken for one (a cut-off in a register or a vertex's own).
  // [OURS: nor is a texture laid over the world, read at two components of a place that are not neighbours (x and z: a campaign map's
  // shroud): NVIDIA's masks are at texture coordinates.]
  const auto over_world = [](const Read& read) {
    const std::array<const Affine*, 2> axes = {&read.uv[0].affine, &read.uv[1].affine};
    return std::ranges::all_of(axes, [](const Affine* axis) { return axis->Moving() && axis->inputs[1] < 0; })
           && axes[0]->inputs[0] / 4 == axes[1]->inputs[0] / 4 && axes[1]->inputs[0] - axes[0]->inputs[0] == 2 && axes[0]->inputs[0] % 4 == 0;
  };
  std::vector<const Read*> masks;
  for (size_t index = 0; index < reads.size(); ++index) {
    if (cut_by[index] && (reads[index].channel == ALPHA || !cut_by_fades[index]) && !over_world(reads[index])) {
      masks.push_back(&reads[index]);
    }
  }
  // [OURS: with nothing but noise against what the vertices carry, a particle's or a glow's opacity, it is no surface: out of the scene.
  // NVIDIA's games mark those as blended.]
  if (masks.empty()) return {.coverage = cut_by_effects.any() ? Coverage::LEFT_OUT : Coverage::SOLID};
  // The steps that give these expressions, in their order (what one is made of is before it); false: too many.
  const auto write_steps = [&](std::span<const uint32_t> wanted, MaskSteps* made, std::span<uint8_t> places) {
    std::vector<bool> needed(expressions.size());
    for (const uint32_t entry : wanted) needed[entry] = true;
    for (size_t index = expressions.size(); index-- > 0;) {
      const Expression& expression = expressions[index];
      if (!needed[index] || expression.operation == Operation::NUMBER || expression.operation == Operation::CONSTANT) continue;
      needed[expression.left] = true;
      needed[expression.right] = true;
    }
    std::vector<uint8_t> step_of(expressions.size());
    for (size_t index = 0; index < expressions.size(); ++index) {
      if (!needed[index]) continue;
      const Expression& expression = expressions[index];
      MaskSteps::Step step = {.operation = expression.operation};
      if (expression.operation == Operation::NUMBER) {
        step.number = expression.left;
      } else if (expression.operation == Operation::CONSTANT) {
        const MaskSteps::Register constant = {.slot = expression.left >> 16, .index = (expression.left >> 2) & 0x3FFF};
        auto known = std::ranges::find(made->registers, constant);
        if (known == made->registers.end()) {
          known = made->registers.insert(known, constant);
        }
        step.left = static_cast<uint8_t>(((known - made->registers.begin()) * 4) + (expression.left & 3));
      } else {
        step.left = step_of[expression.left];
        step.right = step_of[expression.right];
      }
      if (made->steps.size() == MaskSteps::MAX_STEPS || made->registers.size() > MaskSteps::MAX_REGISTERS) return false;
      step_of[index] = static_cast<uint8_t>(made->steps.size());
      made->steps.push_back(step);
    }
    for (size_t entry = 0; entry < wanted.size(); ++entry) places[entry] = step_of[wanted[entry]];
    return true;
  };
  std::ranges::stable_sort(masks, {}, [](const Read* mask) { return std::pair{mask->channel != ALPHA, mask->slot}; });
  for (const Read* mask : masks) {
    // The two components both are made of, next to each other in one register.
    // [OURS: a component of another register is an offset its vertices carry (the damage of a sail as its place in the mask's texture):
    // left out of the matrix, which has no room for a third input.]
    if (layered[mask->slot] || !mask->uv[0].affine.known || !mask->uv[1].affine.known) continue;
    std::map<int, uint32_t> used;  // by register: its components
    for (const Value& axis : mask->uv) {
      for (const int input : axis.affine.inputs) {
        if (input >= 0) {
          used[input / 4] |= 1u << (input % 4);
        }
      }
    }
    const bool one_register = used.size() == 1;
    const auto pairs = std::ranges::count_if(used, [&](const auto& components) { return one_register || std::popcount(components.second) == 2; });
    if (pairs != 1 || std::ranges::any_of(used, [](const auto& components) { return std::popcount(components.second) > 2; })) continue;
    const auto& [uv_register, components] = *std::ranges::find_if(used, [&](const auto& found) { return one_register || std::popcount(found.second) == 2; });
    const int first_component = (std::popcount(components) == 1) ? (std::countr_zero(components) & ~1) : std::countr_zero(components);
    if (((components >> first_component) & ~3u) != 0) continue;
    const int lowest = (uv_register * 4) + first_component;
    dxbc::SignatureElement element;
    if (!dxbc::FindSignatureElement(code, program, "ISGN", [&](const dxbc::SignatureElement& candidate, uint32_t at) {
          return at == static_cast<uint32_t>(uv_register) && ((candidate.mask >> first_component) & 3) == 3;
        }, &element)) {
      continue;
    }
    PixelCoverage found = {
        .coverage = Coverage::MASKED,
        .mask_slot = mask->slot,
        .mask_channel = mask->channel,
        .uv_semantic = std::string(element.name),
        .uv_index = element.index,
        .uv_component = static_cast<UINT>(first_component - std::countr_zero(element.mask)),
    };
    std::array<uint32_t, 6> matrix = {};
    for (size_t axis = 0; axis < 2; ++axis) {
      const Affine& affine = mask->uv[axis].affine;
      for (size_t term = 0; term < 2 && affine.inputs[term] >= 0; ++term) {
        if (affine.inputs[term] / 4 == uv_register) {
          matrix[(axis * 3) + (affine.inputs[term] - lowest)] = affine.factors[term];
        }
      }
      matrix[(axis * 3) + 2] = affine.offset;
    }
    if (matrix != std::array<uint32_t, 6>{ONE, ZERO, ZERO, ZERO, ONE, ZERO} && !write_steps(matrix, &found.transform, found.transform.matrix)) continue;
    // Its cut-off: of several tests the one that drops most, where they are numbers.
    float highest = -1.f;
    for (const Affine& level : limits) {
      const Read& tested = reads[level.inputs[0]];
      if (tested.slot != mask->slot || tested.channel != mask->channel) continue;
      const std::array<uint32_t, 2> line = {level.factors[0], level.offset};
      const auto number = [&](uint32_t index) {
        return (expressions[index].operation == Operation::NUMBER) ? std::optional(std::bit_cast<float>(expressions[index].left)) : std::nullopt;
      };
      const float cutoff = (number(line[0]).value_or(0.f) > 0.f && number(line[1]).has_value()) ? (-*number(line[1]) / *number(line[0])) : 0.f;
      if (cutoff <= highest) continue;
      highest = cutoff;
      MaskLimit limit;
      std::array<uint8_t, 2> steps = {};
      if (write_steps(line, &limit, steps)) {
        limit.factor = steps[0];
        limit.offset = steps[1];
        found.limit = std::move(limit);
      }
    }
    return found;
  }
  return {.coverage = Coverage::LEFT_OUT, .mask_slot = masks.front()->slot, .mask_channel = masks.front()->channel};
}

}  // namespace internal
}  // namespace twattila::rt_scene
