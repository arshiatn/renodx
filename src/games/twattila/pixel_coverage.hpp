/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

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

constexpr UINT NO_UV_REGISTER = UINT_MAX;

// A mask's UV as its pixel shader makes it of an input's: u and v each `input x scale + offset`. A scale is a number, times a
// component of `scale_register` if there is one; an offset a number, plus `offset_factor` times a component of `offset_register`.
struct MaskTransform {
  // A pixel shader constant buffer register, its components for u and v.
  struct Register {
    UINT slot = NO_UV_REGISTER;
    UINT index = 0;
    std::array<uint32_t, 2> components = {};
    bool operator==(const Register&) const = default;
  };
  std::array<float, 2> scale = {1.f, 1.f};
  std::array<float, 2> offset = {};
  std::array<float, 2> offset_factor = {};
  Register scale_register;
  Register offset_register;
  bool operator==(const MaskTransform&) const = default;
};

namespace internal {

enum class Coverage : uint8_t {
  SOLID,     // no discard, or only fades and tests against no texture
  MASKED,    // cut by one channel of a texture
  LEFT_OUT,  // cut by a texture at a UV that could not be followed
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
};

inline PixelCoverage ClassifyCoverage(std::span<const uint8_t> code) {
  constexpr uint32_t OPERAND_TEMP = 0, OPERAND_INPUT = 1, OPERAND_INDEXABLE_TEMP = 3, OPERAND_RESOURCE = 7, OPERAND_CONSTANT_BUFFER = 8;
  constexpr uint32_t VALUE_POSITION = 1;
  constexpr uint32_t MAX_TEMPS = 4096;
  constexpr size_t MAX_READS = 256;
  constexpr uint32_t ALPHA = 3;

  const dxbc::Program program = dxbc::Read(code);
  const auto& tokens = program.tokens;
  if (tokens.empty()) return {.coverage = Coverage::LEFT_OUT};
  // Most shaders have no discard: nothing to follow.
  bool discards = false;
  for (size_t at = 2; at < tokens.size() && !discards;) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {.coverage = Coverage::LEFT_OUT};
    discards = (tokens[at] & 0x7FF) == dxbc::OP_DISCARD;
    at += length;
  }
  if (!discards) return {};

  // `add + factor x register component` (-1: none), the component as slot << 16 | register << 2 | component.
  struct Uniform {
    float add = 0.f;
    float factor = 0.f;
    int64_t component = -1;
    bool operator==(const Uniform&) const = default;
  };
  // One component of a value: `input x scale + offset` (input: register x 4 + component; -1: none, the offset alone).
  struct Value {
    bool written = false;
    bool linear = false;
    int input = -1;
    Uniform scale;
    Uniform offset;
    uint64_t inputs = 0;     // the input registers it depends on
    bool constants = false;  // and whether on a constant buffer
    std::bitset<MAX_READS> masks;  // the texture reads (`reads`) it depends on
    std::bitset<MAX_READS> fades;  // those of them met by a changing threshold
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

  uint64_t position_registers = 0;
  dxbc::SignatureElement position;
  dxbc::FindSignatureElement(code, program, "ISGN", [&](const dxbc::SignatureElement& element, uint32_t found) {
    if (element.system_value == VALUE_POSITION) {
      position_registers |= 1ull << (found & 63);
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

  const auto join = [](const Value& left, const Value& right) {
    if (!left.written) return right;
    if (!right.written) return left;
    Value joined = left;
    joined.inputs |= right.inputs;
    joined.constants = left.constants || right.constants;
    joined.masks |= right.masks;
    joined.fades |= right.fades;
    if (!right.linear || left.input != right.input || left.scale != right.scale || left.offset != right.offset) {
      joined.linear = false;
    }
    return joined;
  };
  const auto uniform_product = [](const Uniform& left, const Uniform& right) -> std::optional<Uniform> {
    if (left.component >= 0 && right.component >= 0) return {};
    const Uniform& number = (left.component < 0) ? left : right;
    const Uniform& other = (left.component < 0) ? right : left;
    return Uniform{.add = number.add * other.add, .factor = number.add * other.factor, .component = other.component};
  };
  const auto uniform_sum = [](const Uniform& left, const Uniform& right) -> std::optional<Uniform> {
    if (left.component >= 0 && right.component >= 0 && left.component != right.component) return {};
    return Uniform{.add = left.add + right.add, .factor = left.factor + right.factor, .component = std::max(left.component, right.component)};
  };
  const auto product = [&](const Value& left, const Value& right) {
    Value value = join(left, right);
    value.linear = false;
    if (!left.linear || !right.linear || (left.input >= 0 && right.input >= 0)) return value;
    const Value& moving = (left.input >= 0) ? left : right;
    const Value& factor = (left.input >= 0) ? right : left;
    const auto scale = uniform_product(moving.scale, factor.offset);
    const auto offset = uniform_product(moving.offset, factor.offset);
    if (scale.has_value() && offset.has_value()) {
      value.linear = true;
      value.input = moving.input;
      value.scale = *scale;
      value.offset = *offset;
    }
    return value;
  };
  const auto sum = [&](const Value& left, const Value& right) {
    Value value = join(left, right);
    value.linear = false;
    // A texture's value against something else that changes over the surface or by a constant buffer (a dissolve's or a
    // see-through hole's threshold), not against a number.
    for (const auto& [texture, threshold] : {std::pair{&left, &right}, std::pair{&right, &left}}) {
      if (texture->masks.any() && threshold->masks.none() && (threshold->constants || threshold->inputs != 0)) {
        value.fades |= texture->masks;
      }
    }
    if (left.linear && right.linear && (left.input < 0 || right.input < 0 || left.input == right.input)) {
      const auto scale = uniform_sum(left.scale, right.scale);
      const auto offset = uniform_sum(left.offset, right.offset);
      if (scale.has_value() && offset.has_value()) {
        value.linear = true;
        value.input = std::max(left.input, right.input);
        value.scale = *scale;
        value.offset = *offset;
      }
      return value;
    }
    // A UV shifted by what is no number and no constant (parallax: along the view, as far as a height map says): the UV before the
    // shift, NVIDIA's form for the mask of such a surface.
    if ((left.linear && left.input >= 0) != (right.linear && right.input >= 0)) {
      const Value& base = (left.linear && left.input >= 0) ? left : right;
      const Value& shift = (left.linear && left.input >= 0) ? right : left;
      if (shift.masks.any() || (shift.inputs & ~(1ull << ((base.input / 4) & 63))) != 0) {
        value.linear = true;
        value.input = base.input;
        value.scale = base.scale;
        value.offset = base.offset;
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
        value.linear = false;
        break;
      case OPERAND_INPUT:
        value.linear = !operand.relative;
        value.inputs = operand.relative ? UINT64_MAX : (1ull << (operand.index[0] & 63));
        value.input = static_cast<int>((operand.index[0] * 4) + from);
        value.scale.add = 1.f;
        break;
      case OPERAND_CONSTANT_BUFFER:
        value.linear = !operand.relative;
        value.constants = true;
        value.offset = {.factor = 1.f, .component = (int64_t{operand.index[0]} << 16) | (operand.index[1] << 2) | from};
        break;
      case dxbc::OPERAND_IMMEDIATE:
        value.linear = true;
        value.offset.add = std::bit_cast<float>(operand.values[from]);
        break;
      default:
        break;
    }
    if (operand.negated) {
      value = product(value, Value{.written = true, .linear = true, .offset = {.add = -1.f}});
    } else if (operand.modified) {
      value.linear = false;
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
              value = join(value, other[temp][component]);
              value.masks |= block.condition;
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
      value.linear = false;
      results.fill(value);
      const bool sampled = opcode == dxbc::OP_SAMPLE || opcode == dxbc::OP_SAMPLE_L || opcode == dxbc::OP_SAMPLE_D || opcode == dxbc::OP_SAMPLE_B;
      if (resource != sources.end() && sampled && !resource->relative) {
        const std::array<Value, 2> uv = {read(sources[0], 0), read(sources[0], 1)};
        // At the pixel's place (a dither's noise) or at one place: no mask.
        const uint64_t uv_inputs = uv[0].inputs | uv[1].inputs;
        if ((uv_inputs & ~position_registers) != 0) {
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
            results[component].masks.set(place->second);
          }
        }
      }
    } else {
      for (uint32_t component = 0; component < 4; ++component) {
        Value value = read(sources[0], component);
        for (const dxbc::Operand& source : sources.subspan(1)) value = join(value, read(source, component));
        value.linear = false;
        if (opcode == dxbc::OP_MOV) {
          value = read(sources[0], component);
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
        }
        if (((tokens[at] >> 13) & 1) != 0) {
          value.linear = false;
        }
        results[component] = value;
      }
    }
    for (const dxbc::Operand& destination : std::span(operands).first(destinations)) {
      for (uint32_t component = 0; component < 4; ++component) {
        if (((destination.select >> component) & 1) == 0) continue;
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
  std::vector<const Read*> masks;
  for (size_t index = 0; index < reads.size(); ++index) {
    if (cut_by[index] && (reads[index].channel == ALPHA || !cut_by_fades[index])) {
      masks.push_back(&reads[index]);
    }
  }
  if (masks.empty()) return {};
  std::ranges::stable_sort(masks, {}, [](const Read* mask) { return std::pair{mask->channel != ALPHA, mask->slot}; });
  for (const Read* mask : masks) {
    const auto& [u, v] = mask->uv;
    if (!u.linear || !v.linear || u.input < 0 || v.input != u.input + 1 || u.input / 4 != v.input / 4) continue;
    PixelCoverage found = {.coverage = Coverage::MASKED, .mask_slot = mask->slot, .mask_channel = mask->channel};
    bool fits = true;
    for (size_t axis = 0; axis < 2; ++axis) {
      const Uniform& scale = mask->uv[axis].scale;
      const Uniform& offset = mask->uv[axis].offset;
      // A register for both axes, or for neither; a scale is no sum of a number and a register.
      fits = fits && (scale.component < 0 || scale.add == 0.f);
      found.transform.scale[axis] = (scale.component < 0) ? scale.add : scale.factor;
      found.transform.offset[axis] = offset.add;
      found.transform.offset_factor[axis] = offset.factor;
      for (const auto& [component, constant] : {std::pair{scale.component, &found.transform.scale_register},
                                                std::pair{offset.component, &found.transform.offset_register}}) {
        const auto slot = (component < 0) ? NO_UV_REGISTER : static_cast<UINT>(component >> 16);
        const auto index = (component < 0) ? 0u : static_cast<UINT>((component >> 2) & 0x3FFF);
        fits = fits && (axis == 0 || (constant->slot == slot && constant->index == index));
        constant->slot = slot;
        constant->index = index;
        constant->components[axis] = (component < 0) ? 0u : static_cast<uint32_t>(component & 3);
      }
    }
    dxbc::SignatureElement element;
    if (!fits
        || !dxbc::FindSignatureElement(code, program, "ISGN", [&](const dxbc::SignatureElement& candidate, uint32_t at) {
             return at == static_cast<uint32_t>(u.input / 4) && ((candidate.mask >> (u.input % 4)) & 3) == 3;
           }, &element)) {
      continue;
    }
    found.uv_semantic = std::string(element.name);
    found.uv_index = element.index;
    found.uv_component = static_cast<UINT>(u.input % 4) - static_cast<UINT>(std::countr_zero(element.mask));
    return found;
  }
  return {.coverage = Coverage::LEFT_OUT, .mask_slot = masks.front()->slot, .mask_channel = masks.front()->channel};
}

}  // namespace internal
}  // namespace twattila::rt_scene
