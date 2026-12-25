/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "./dxbc.hpp"
#include "./frame_history.hpp"

// Warhammer I to III, Troy and Pharaoh: an emitter can hold its particles at N pixels or more (embers, sparks, snow). The vertex shader
// counts them in render pixels, so below 100 % the smallest sparks came out up to three times too big and as bright as big ones. Their
// limit follows the draw's share of its target, so a spark has its size of 100 %; where its longer edge (a stretch by its speed left out) is
// less than a pixel of the target the raster misses it, so it is drawn one pixel wide and as much fainter as its area grew.
// [NV: RTX Remix, dxvk-remix a437ee8c7, src/dxvk/shaders/rtx/pass/particles/particle_screen_size.h:111-160: the size the larger of the
// projected and the minimum, the opacity x (old area / new area) ^ coverage; particle_system_generate_geometry.comp.slang:229-251: one
// factor for both edges, a trail keeps its length; documentation/particle-screen-size.md:9-11, 28: render pixels, coverage 1, a minimum of
// 1 pixel. A size that is a look counts in the output's pixels: src/dxvk/rtx_render/rtx_dust_particles.cpp:212-214.]
// Warhammer I, II, Troy and Pharaoh measure a particle from the picture's middle, so the camera's jitter counted as size and the size also
// jumped from frame to frame: measured from the particle's own centre, at 100 % too [NV: particle_screen_size.h:79-87; Warhammer III's own
// shaders do it].
// The patched shader is bound for the draw alone, where the render scale made the draw's viewport or the camera is jittered: else, and in the
// fixed-size maps the same shaders draw (Warhammer III), the game's own runs.
namespace twattila::particle_size {

namespace internal {

using Microsoft::WRL::ComPtr;

// cb12[0]: xy the viewport over its target, zw the viewport in pixels (0: no particle widened to a pixel). Unbound (0): the game's sizes, to
// the bit.
constexpr uint32_t SLOT = 12;

// The game's vertex shader `code` with the limit above; empty: not exactly one limit and one opacity as these shaders write them:
//   mov S.x, 1;  mul P.xy, size, S.xy;  (mov P.zw, distance, 1);  dp4 _, P, projection's row (x, y, w);  div X, _, _
//   mul X, _, viewport constant;  mul X, X, 0.5;  div A, N, X;  max A, A, 1;  mul B, size, A;  movc _, flag, B, size (or none)
//   mov COLOR.xyzw, r, or mul COLOR.w, a, b (the constants of a particle not drawn aside)
// S.y the stretch by its speed, X the projected size in both axes with the centre's place in it (Warhammer III: the width alone, rows x and w,
// and the centre taken off again: two dp2, div, add), N the limit.
inline std::vector<uint8_t> Patch(std::span<const uint8_t> code) {
  using dxbc::OP_ADD, dxbc::OP_AND, dxbc::OP_CUSTOMDATA, dxbc::OP_DCL_CONSTANT_BUFFER, dxbc::OP_DIV, dxbc::OP_DP2, dxbc::OP_DP4, dxbc::OP_LT,
      dxbc::OP_MAD, dxbc::OP_MAX, dxbc::OP_MIN, dxbc::OP_MOV, dxbc::OP_MOVC, dxbc::OP_MUL;
  using dxbc::Operand;
  constexpr uint32_t TEMP = dxbc::internal::OPERAND_TEMP;
  constexpr uint32_t OUTPUT = dxbc::internal::OPERAND_OUTPUT;
  constexpr uint32_t CONSTANT_BUFFER = 8;
  constexpr uint32_t SATURATE = 1u << 13;
  constexpr uint32_t HALF = 0x3F000000;
  constexpr uint32_t ONE = 0x3F800000;
  struct Instruction {
    size_t at = 0;
    size_t end = 0;
    uint32_t opcode = 0;
    std::vector<Operand> operands;
  };

  dxbc::internal::OpenShader shader;
  if (!dxbc::internal::Open(code, dxbc::internal::VERTEX_PROGRAM, &shader) || shader.temps_at == 0) return {};
  std::vector<uint32_t>& tokens = shader.program.tokens;
  const auto color = std::ranges::find_if(shader.outputs, [](const dxbc::internal::Element& output) {
    return output.index == 0 && dxbc::internal::Named(output, "color");
  });
  if (color == shader.outputs.end() || color->mask != 0xF) return {};
  size_t constants_end = 0;
  for (size_t at = 2; at < shader.first_instruction; at += dxbc::Length(tokens, at)) {
    if ((tokens[at] & 0x7FF) != OP_DCL_CONSTANT_BUFFER) continue;
    if (tokens[at + 2] == SLOT) return {};
    constants_end = at + dxbc::Length(tokens, at);
  }
  if (constants_end == 0) return {};
  std::vector<Instruction> instructions;
  for (size_t at = shader.first_instruction; at < tokens.size();) {
    Instruction instruction = {.at = at, .end = at + dxbc::Length(tokens, at), .opcode = tokens[at] & 0x7FF};
    if (instruction.opcode != OP_CUSTOMDATA) {
      for (size_t next = dxbc::internal::FirstOperand(tokens, at); next < instruction.end;) {
        Operand operand;
        const size_t length = dxbc::ParseOperand(tokens, next, instruction.end, &operand);
        if (length == 0) return {};
        instruction.operands.push_back(operand);
        next += length;
      }
    }
    at = instruction.end;
    instructions.push_back(std::move(instruction));
  }

  // A read as it stands of a register with four components.
  const auto plain = [&](const Operand& operand) { return (tokens[operand.at] & 3) == 2 && operand.mode != 0 && !operand.modified; };
  const auto writes = [&](const Instruction& instruction, uint32_t opcode) {
    return instruction.opcode == opcode && instruction.operands.size() == 3 && instruction.operands[0].type == TEMP
           && (tokens[instruction.at] & SATURATE) == 0;
  };
  const auto reads = [](const Operand& operand, const Operand& written) {
    return operand.type == TEMP && !operand.modified && operand.index[0] == written.index[0];
  };
  // op A, A, value: the components it writes from the same ones.
  const auto in_place = [&](const Instruction& instruction, uint32_t value) {
    for (uint32_t component = 0; component < 4; ++component) {
      if ((instruction.operands[0].select & (1u << component)) == 0) continue;
      if (instruction.operands[1].Component(component) != component || instruction.operands[2].values[component] != value) return false;
    }
    return reads(instruction.operands[1], instruction.operands[0]) && instruction.operands[2].type == dxbc::OPERAND_IMMEDIATE;
  };
  const auto same_place = [](const Operand& a, const Operand& b) { return a.index[0] == b.index[0] && a.select == b.select; };
  const auto same_register = [](const Operand& a, const Operand& b) { return a.type == b.type && a.index[0] == b.index[0]; };

  // The limit. Of each register read there: its components for the width and the height.
  struct Read {
    Operand operand;
    uint32_t x = 0;
    uint32_t y = 0;
  };
  size_t site = 0;
  Read limit;
  Read size;
  Read viewport;
  std::optional<Read> flag;  // none: every particle that gets here has a limit
  Operand edge;              // P
  Read stretch;              // S.y
  std::array<Operand, 3> rows;
  bool width_alone = false;
  for (size_t index = 11; index + 3 < instructions.size(); ++index) {
    const Instruction& pixels = instructions[index - 2];
    const Instruction& half = instructions[index - 1];
    const Instruction& divide = instructions[index];
    const Instruction& larger = instructions[index + 1];
    const Instruction& widen = instructions[index + 2];
    const Instruction& pick = instructions[index + 3];
    if (!writes(pixels, OP_MUL) || !writes(half, OP_MUL) || !writes(divide, OP_DIV) || !writes(larger, OP_MAX) || !writes(widen, OP_MUL)) continue;
    const Operand& ratio = divide.operands[0];
    if (!same_place(larger.operands[0], ratio) || !in_place(larger, ONE) || !same_place(half.operands[0], pixels.operands[0]) || !in_place(half, HALF)
        || !plain(divide.operands[1]) || !plain(divide.operands[2]) || !reads(divide.operands[2], half.operands[0])
        || (!reads(widen.operands[1], ratio) && !reads(widen.operands[2], ratio))) {
      continue;
    }
    const uint32_t ratio_x = std::countr_zero(ratio.select);
    const uint32_t ratio_y = std::bit_width(ratio.select) - 1;
    const Read projected = {.operand = divide.operands[2], .x = divide.operands[2].Component(ratio_x), .y = divide.operands[2].Component(ratio_y)};
    if (std::popcount(ratio.select) > 2 || half.operands[0].select != ((1u << projected.x) | (1u << projected.y))) continue;
    const Operand& constant = pixels.operands[pixels.operands[1].type == CONSTANT_BUFFER ? 1 : 2];
    const Read target = {.operand = constant, .x = constant.Component(projected.x), .y = constant.Component(projected.y)};
    if (constant.type != CONSTANT_BUFFER || !plain(constant) || target.x != 0 || target.y != (ratio_x == ratio_y ? 0u : 1u)) continue;
    std::optional<Read> picked;
    if (pick.opcode == OP_MOVC && plain(pick.operands[1]) && reads(pick.operands[2], widen.operands[0])) {
      const Operand& condition = pick.operands[1];
      picked = {.operand = condition, .x = condition.Component(std::countr_zero(pick.operands[0].select)), .y = condition.Component(std::bit_width(pick.operands[0].select) - 1)};
      // Read before the division: not one of the values made from there on.
      const bool made_since = std::ranges::any_of(std::array{&divide, &widen}, [&](const Instruction* instruction) {
        return reads(condition, instruction->operands[0]) && (instruction->operands[0].select & (1u << picked->x)) != 0;
      });
      if (picked->x != picked->y || made_since) continue;
    } else if (pick.opcode == OP_MOVC) {
      continue;
    }

    // The edge's lines before it. What the patch reads again there stays as they wrote it.
    const bool centered = instructions[index - 3].opcode == OP_ADD;
    const size_t first = index - (centered ? 9 : 6);
    const auto is_row = [&](const Instruction& row) { return writes(row, OP_DP4) && same_register(row.operands[1], instructions[first].operands[1]) && plain(row.operands[1]); };
    if (centered != (ratio_x == ratio_y) || !std::ranges::all_of(std::span(instructions).subspan(first, centered ? 2 : 3), is_row)
        || (!centered && !writes(instructions[index - 3], OP_DIV))) {
      continue;
    }
    size_t stretched = first - 1;
    while (stretched > 1 && instructions[stretched].opcode == OP_MOV) --stretched;
    const Instruction& stretching = instructions[stretched];
    const Instruction& one = instructions[stretched - 1];
    const Operand& widened = widen.operands[reads(widen.operands[1], ratio) ? 2 : 1];
    if (!writes(stretching, OP_MUL) || stretching.operands[0].select != 0x3 || !same_register(stretching.operands[0], instructions[first].operands[1])) continue;
    const bool size_first = same_register(stretching.operands[1], widened);
    const Operand& unstretched = stretching.operands[size_first ? 1 : 2];
    const Operand& factor = stretching.operands[size_first ? 2 : 1];
    const uint32_t height = std::bit_width(widen.operands[0].select) - 1;
    if (!same_register(unstretched, widened) || unstretched.Component(0) != widened.Component(std::countr_zero(widen.operands[0].select))
        || unstretched.Component(1) != widened.Component(height) || !plain(factor) || factor.type != TEMP || one.opcode != OP_MOV
        || !same_register(one.operands[0], factor) || (one.operands[0].select & (1u << factor.Component(0))) == 0
        || one.operands[1].type != dxbc::OPERAND_IMMEDIATE || one.operands[1].values[factor.Component(0)] != ONE) {
      continue;
    }
    const auto overwritten = [&](size_t from, const Operand& operand, uint32_t mask) {
      return std::ranges::any_of(std::span(instructions).subspan(from, index - from), [&](const Instruction& instruction) {
        return !instruction.operands.empty() && same_register(instruction.operands[0], operand) && (instruction.operands[0].select & mask) != 0;
      });
    };
    if (overwritten(stretched, factor, 1u << factor.Component(1)) || overwritten(first, stretching.operands[0], centered ? 0x3 : 0xC)) continue;
    if (site != 0) return {};
    edge = instructions[first].operands[1];
    stretch = {.operand = factor, .x = factor.Component(1), .y = factor.Component(1)};
    if (!centered) rows = {instructions[first].operands[2], instructions[first + 1].operands[2], instructions[first + 2].operands[2]};
    width_alone = centered;
    site = index;
    limit = {.operand = divide.operands[1], .x = divide.operands[1].Component(ratio_x), .y = divide.operands[1].Component(ratio_y)};
    size = projected;
    viewport = target;
    flag = picked;
  }
  if (site == 0) return {};

  // The opacity.
  size_t opacity = 0;
  for (size_t index = 0; index < instructions.size(); ++index) {
    const auto& [at, end, opcode, operands] = instructions[index];
    if (operands.empty() || operands[0].type != OUTPUT || operands[0].index[0] != color->reg || (operands[0].select & 8) == 0) continue;
    if (opcode == OP_MOV && operands[1].type == dxbc::OPERAND_IMMEDIATE) continue;
    const bool product = (opcode == OP_MUL && operands[0].select == 8 && plain(operands[2]));
    if ((opcode != OP_MOV && !product) || !plain(operands[1]) || (tokens[at] & SATURATE) != 0 || opacity != 0 || index < site) return {};
    opacity = index;
  }
  if (opacity == 0) return {};

  // Four temporaries of the patch's own; `faded`.w is the opacity's share from the program's first instruction on.
  const uint32_t least = tokens[shader.temps_at];
  const uint32_t drawn = least + 1;
  const uint32_t faded = least + 2;
  const uint32_t projected = least + 3;
  std::vector<uint32_t> added;
  const auto emit = [&](uint32_t opcode, uint32_t type, uint32_t mask, uint32_t reg, std::initializer_list<std::vector<uint32_t>> sources) {
    const size_t start = added.size();
    added.insert(added.end(), {opcode, dxbc::internal::MaskedOperand(type, mask), reg});
    for (const auto& source : sources) added.insert(added.end(), source.begin(), source.end());
    added[start] |= static_cast<uint32_t>(added.size() - start) << 24;
  };
  // Sources whose x and z are the component `x`, y and w the component `y`: both pairs of a destination read them.
  const auto swizzle = [](uint32_t x, uint32_t y) { return 2u | (1u << 2) | ((x | (y << 2) | (x << 4) | (y << 6)) << 4); };
  const auto temp = [&](uint32_t reg, uint32_t x, uint32_t y) { return std::vector<uint32_t>{swizzle(x, y) | (TEMP << 12) | (1u << 20), reg}; };
  const auto share = [&](uint32_t x, uint32_t y) { return std::vector<uint32_t>{swizzle(x, y) | (CONSTANT_BUFFER << 12) | (2u << 20), SLOT, 0u}; };
  const auto game = [&](const Operand& operand, uint32_t x, uint32_t y) {
    const auto start = tokens.begin() + static_cast<std::ptrdiff_t>(operand.at);
    std::vector<uint32_t> copied(start, start + static_cast<std::ptrdiff_t>(operand.length));
    copied[0] = (copied[0] & ~0xFFFu) | swizzle(x, y);
    return copied;
  };
  const auto literal = [](float value) { return std::vector<uint32_t>{dxbc::IMMEDIATE_SCALAR, std::bit_cast<uint32_t>(value)}; };
  const auto copy = [&](size_t at, size_t end) {
    added.insert(added.end(), tokens.begin() + static_cast<std::ptrdiff_t>(at), tokens.begin() + static_cast<std::ptrdiff_t>(end));
  };

  // The projected size (Warhammer III: the height as the edge's, over the width). The centre's place, which the dp4s left in it, taken off
  // [NV: particle_screen_size.h:79-87]; unbound: the game's.
  if (width_alone) {
    emit(OP_MOV, TEMP, 0x1, projected, {game(size.operand, size.x, size.x)});
    emit(OP_DIV, TEMP, 0x2, projected, {game(edge, 1, 1), game(edge, 0, 0)});
  } else {
    for (uint32_t row = 0; row < 3; ++row) emit(OP_DP2, TEMP, 1u << row, projected, {game(edge, 2, 3), game(rows[row], 2, 3)});
    emit(OP_DIV, TEMP, 0x3, projected, {temp(projected, 0, 1), temp(projected, 2, 2)});
    emit(OP_MUL, TEMP, 0x3, projected, {temp(projected, 0, 1), game(viewport.operand, viewport.x, viewport.y)});
    emit(OP_MAD, TEMP, 0x3, projected, {temp(projected, 0, 1), literal(-0.5f), game(size.operand, size.x, size.y)});
    emit(OP_MOVC, TEMP, 0x3, projected, {share(0, 1), temp(projected, 0, 1), game(size.operand, size.x, size.y)});
  }
  // The limit x the share (unbound: x 1).
  emit(OP_MOVC, TEMP, 0x3, least, {share(viewport.x, viewport.y), share(viewport.x, viewport.y), literal(1.f)});
  emit(OP_MUL, TEMP, 0x3, least, {temp(least, 0, 1), game(limit.operand, limit.x, limit.y)});
  // A pixel of the target, in the pixels the shader counts; 0 (nothing below it) unbound, without a limit, and behind the camera, where the
  // size stays the game's [NV: particle_screen_size.h:69-72, KeepWorldSize].
  emit(OP_LT, TEMP, 0x3, faded, {literal(0.f), temp(projected, 0, 1)});
  emit(OP_AND, TEMP, 0x1, faded, {temp(faded, 0, 0), temp(faded, 1, 1)});
  if (flag.has_value()) emit(OP_MOVC, TEMP, 0x1, faded, {temp(faded, 0, 0), game(flag->operand, flag->x, flag->x), literal(0.f)});
  emit(OP_DIV, TEMP, 0xC, least, {game(viewport.operand, viewport.x, viewport.y), share(2 + viewport.x, 2 + viewport.y)});
  emit(OP_MOVC, TEMP, 0xC, least, {share(2 + viewport.x, 2 + viewport.y), temp(least, 2, 3), literal(0.f)});
  emit(OP_MOVC, TEMP, 0xC, least, {temp(faded, 0, 0), temp(least, 2, 3), literal(0.f)});
  // `drawn`: xy the size it has at 100 %, z its height without the stretch (a slow spark's below 1 is no trail: its real height) [NV:
  // particle_system_generate_geometry.comp.slang:236], w the factor that makes the longer edge a pixel (no pixel: 1).
  emit(OP_MAX, TEMP, 0x3, drawn, {temp(least, 0, 1), temp(projected, 0, 1)});
  if (width_alone) emit(OP_MUL, TEMP, 0x2, drawn, {temp(drawn, 0, 0), temp(projected, 1, 1)});
  emit(OP_MAX, TEMP, 0x4, drawn, {game(stretch.operand, stretch.x, stretch.y), literal(1.f)});
  emit(OP_DIV, TEMP, 0x4, drawn, {temp(drawn, 1, 1), temp(drawn, 2, 2)});
  emit(OP_DIV, TEMP, 0x3, faded, {temp(least, 2, 3), temp(drawn, 0, 2)});
  emit(OP_MIN, TEMP, 0x1, faded, {temp(faded, 0, 0), temp(faded, 1, 1)});
  emit(OP_MAX, TEMP, 0x8, drawn, {temp(faded, 0, 0), literal(1.f)});
  emit(OP_LT, TEMP, 0x4, faded, {literal(1.f), temp(drawn, 3, 3)});
  // Widened by it, the stretch as long as before: height + (factor - 1) x the unstretched height.
  emit(OP_MUL, TEMP, 0x1, faded, {temp(drawn, 0, 0), temp(drawn, 3, 3)});
  emit(OP_ADD, TEMP, 0x2, faded, {temp(drawn, 3, 3), literal(-1.f)});
  emit(OP_MAD, TEMP, 0x2, faded, {temp(drawn, 2, 2), temp(faded, 1, 1), temp(drawn, 1, 1)});
  emit(OP_MOVC, TEMP, 0x3, least, {temp(faded, 2, 2), temp(faded, 0, 1), temp(least, 0, 1)});
  emit(OP_DIV, TEMP, 0x3, faded, {temp(drawn, 0, 1), temp(faded, 0, 1)});
  // The one ratio is the width's: the height's over it, for the game's product below.
  if (width_alone) {
    emit(OP_DIV, TEMP, 0x4, drawn, {temp(faded, 0, 0), temp(faded, 1, 1)});
    emit(OP_MOVC, TEMP, 0x4, drawn, {temp(faded, 2, 2), temp(drawn, 2, 2), literal(1.f)});
  }
  // The areas' ratio.
  emit(OP_MUL, TEMP, 0x8, faded, {temp(faded, 0, 0), temp(faded, 1, 1)});
  emit(OP_MOVC, TEMP, 0x8, faded, {temp(faded, 2, 2), temp(faded, 3, 3), literal(1.f)});
  // The game's own division takes them in place of its limit and of its measured size: the ratio's height reads y, its width x.
  const Instruction& divide = instructions[site];
  const uint32_t ratio_mask = divide.operands[0].select;
  const uint32_t larger = (std::popcount(ratio_mask) == 2 ? 1u << (2 * (std::bit_width(ratio_mask) - 1)) : 0u);
  const size_t division = added.size();
  copy(divide.at, limit.operand.at);
  added.insert(added.end(), {2u | (1u << 2) | (larger << 4) | (TEMP << 12) | (1u << 20), least});
  if (width_alone) {
    copy(size.operand.at, divide.end);
  } else {
    added.insert(added.end(), {2u | (1u << 2) | (larger << 4) | (TEMP << 12) | (1u << 20), projected});
  }
  added[division] = (added[division] & ~(0x7Fu << 24)) | (static_cast<uint32_t>(added.size() - division) << 24);
  const std::vector<uint32_t> limited = std::exchange(added, {});
  const Instruction& widen = instructions[site + 2];
  if (width_alone) {
    const uint32_t height = std::bit_width(widen.operands[0].select) - 1;
    emit(OP_MUL, TEMP, 1u << height, widen.operands[0].index[0], {temp(widen.operands[0].index[0], height, height), temp(drawn, 2, 2)});
  }
  const std::vector<uint32_t> heightened = std::exchange(added, {});

  const Instruction& color_write = instructions[opacity];
  if (color_write.opcode == OP_MOV) {
    copy(color_write.at, color_write.end);
    const uint32_t alpha = color_write.operands[1].Component(3);
    emit(OP_MUL, OUTPUT, 0x8, color->reg, {game(color_write.operands[1], alpha, alpha), temp(faded, 3, 3)});
  } else {
    const uint32_t a = color_write.operands[1].Component(3);
    const uint32_t b = color_write.operands[2].Component(3);
    // Their geometry shader drops what is not above 0.01: a particle it would draw stays just above it [NV:
    // particle_system_generate_geometry.comp.slang:156, 250: tested before it is made fainter].
    emit(OP_MUL, TEMP, 0x1, faded, {game(color_write.operands[1], a, a), game(color_write.operands[2], b, b)});
    emit(OP_MUL, TEMP, 0x2, faded, {temp(faded, 0, 0), temp(faded, 3, 3)});
    emit(OP_MAX, TEMP, 0x2, faded, {temp(faded, 1, 1), literal(0.0100001f)});
    emit(OP_MIN, OUTPUT, 0x8, color->reg, {temp(faded, 0, 0), temp(faded, 1, 1)});
  }
  const std::vector<uint32_t> fainter = std::exchange(added, {});
  emit(OP_MOV, TEMP, 0x8, faded, {literal(1.f)});

  // From the back: the places before stay.
  const auto replace = [&](size_t at, size_t end, std::span<const uint32_t> with) {
    tokens.erase(tokens.begin() + static_cast<std::ptrdiff_t>(at), tokens.begin() + static_cast<std::ptrdiff_t>(end));
    tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(at), with.begin(), with.end());
  };
  replace(color_write.at, color_write.end, fainter);
  replace(widen.end, widen.end, heightened);
  replace(divide.at, divide.end, limited);
  replace(shader.first_instruction, shader.first_instruction, added);
  tokens[shader.temps_at] += 4;
  replace(constants_end, constants_end, dxbc::ConstantBufferDeclaration(SLOT, 1));
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, shader.program);
}

struct Runtime {
  std::shared_mutex mutex;
  // The patched shaders, by the game's own (its pipeline's handle).
  std::unordered_map<uint64_t, ComPtr<ID3D11VertexShader>> shaders;
  std::vector<uint32_t> hashes;
  std::array<float, 2> (*frame_share)() = nullptr;
  bool (*jittered)() = nullptr;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Buffer> constants;
  std::atomic_bool first_run_logged = false;
};
static Runtime runtime;

// The draw our shader is bound for: what the game had there, and cb12.
struct Drawn {
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11Buffer> buffer;     // the game's, or the render scale's (view_share.hpp)
  ComPtr<ID3D11Buffer> constants;  // ours; null: no such draw now
  std::array<float, 4> values = {};
};
static thread_local Drawn drawn;

inline void OnInitPipeline(renodx::utils::pipeline::PipelineInfo* info, uint32_t subobject_count, const reshade::api::pipeline_subobject* subobjects) {
  if (info->device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& details : info->shader_details) {
    if (std::ranges::find(runtime.hashes, details.shader_hash) == runtime.hashes.end()) continue;
    for (const auto& subobject : std::span(subobjects, subobject_count)) {
      const auto* desc = static_cast<const reshade::api::shader_desc*>(subobject.data);
      if (subobject.type != reshade::api::pipeline_subobject_type::vertex_shader || desc == nullptr || desc->code == nullptr) continue;
      auto* native = reinterpret_cast<ID3D11Device*>(info->device->get_native());
      renodx::utils::directx::TryNativeFromReShadeProxy(&native);
      const std::vector<uint8_t> code = Patch({static_cast<const uint8_t*>(desc->code), desc->code_size});
      ComPtr<ID3D11VertexShader> shader;
      if (code.empty() || FAILED(native->CreateVertexShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) {
        renodx::utils::log::w(std::format("[Total War] Smallest particles: vs {:08X} is not as expected, it stays the game's.", details.shader_hash));
        continue;
      }
      const std::unique_lock lock(runtime.mutex);
      runtime.shaders.insert_or_assign(info->pipeline.handle, std::move(shader));
    }
  }
}

inline void OnDestroyPipeline(const renodx::utils::pipeline::PipelineInfo& info) {
  const std::unique_lock lock(runtime.mutex);
  runtime.shaders.erase(info.pipeline.handle);
}

constexpr auto OnDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const std::array<float, 2> frame_share = runtime.frame_share();
  const bool jittered = runtime.jittered != nullptr && runtime.jittered();
  const bool below_full = frame_share[0] > 0.f && frame_share[0] < 1.f;
  if (!below_full && !jittered) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return {};
  std::optional<frame_history::ScaledDraw> scaled;
  if (below_full) scaled = frame_history::RenderScaleDraw(native, frame_share);
  if (!scaled.has_value() && !jittered) return {};
  Drawn draw;
  native->VSGetShader(draw.shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11VertexShader> patched;
  {
    const std::unique_lock lock(runtime.mutex);
    const auto found = runtime.shaders.find(reinterpret_cast<uint64_t>(draw.shader.Get()));
    if (found == runtime.shaders.end()) return {};
    patched = found->second;
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    if (runtime.device != device) {
      runtime.device = device;
      constexpr D3D11_BUFFER_DESC DESC = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      if (FAILED(device->CreateBuffer(&DESC, nullptr, runtime.constants.ReleaseAndGetAddressOf()))) {
        renodx::utils::log::w("[Total War] Smallest particles: no constant buffer, they stay the game's.");
      }
    }
    draw.constants = runtime.constants;
  }
  if (!draw.constants) return {};
  // Not scaled: the centre's place alone comes off (in a view without the jitter it is 0).
  draw.values = {1.f, 1.f, 0.f, 0.f};
  if (scaled.has_value()) {
    const auto& [viewport, width, height] = *scaled;
    draw.values = {viewport.Width / width, viewport.Height / height, viewport.Width, viewport.Height};
  }
  // Written at every draw: a deferred context's copy runs at its own place in the frame.
  native->UpdateSubresource(draw.constants.Get(), 0, nullptr, draw.values.data(), 0, 0);
  native->VSGetConstantBuffers(SLOT, 1, draw.buffer.GetAddressOf());
  native->VSSetConstantBuffers(SLOT, 1, draw.constants.GetAddressOf());
  native->VSSetShader(patched.Get(), nullptr, 0);
  drawn = std::move(draw);
  if (!runtime.first_run_logged.exchange(true, std::memory_order_relaxed)) {
    renodx::utils::log::i(std::format("[Total War] First run: smallest particles (vs {:08X}).", command.matched_shader_hash));
  }
  return {.finalize_callback = [](Context& post, const void*) {
    auto* post_native = reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&post_native);
    post_native->VSSetShader(drawn.shader.Get(), nullptr, 0);
    post_native->VSSetConstantBuffers(SLOT, 1, drawn.buffer.GetAddressOf());
    drawn = {};
  }};
};

}  // namespace internal

// Another viewport for the particle draw in progress (particle_layer.hpp: its layer's, then the game's again): the smallest size is a pixel of
// that one. Nothing while no such draw runs, or none is widened to a pixel (100 %).
inline void FollowViewport(ID3D11DeviceContext* native, const D3D11_VIEWPORT& viewport) {
  auto& drawn = internal::drawn;
  if (!drawn.constants || drawn.values[2] == 0.f) return;
  drawn.values[2] = viewport.Width;
  drawn.values[3] = viewport.Height;
  native->UpdateSubresource(drawn.constants.Get(), 0, nullptr, drawn.values.data(), 0, 0);
}

// `hashes`: the game's vertex shaders with the limit; `frame_share`: the 3D image's size over the display's while the add-on's upscaler draws it
// below 100 %, else 0 or 1; `jittered`: the camera is this frame (null: the game's shaders take the centre off themselves). Before every other
// callback on those shaders' draws: the smoke's capture and the held sprites then take our shader, the half-size layer its own viewport. The
// games draw them direct and indirect.
inline void Install(std::span<const uint32_t> hashes, std::array<float, 2> (*frame_share)(), bool (*jittered)() = nullptr) {
  internal::runtime.hashes.assign(hashes.begin(), hashes.end());
  internal::runtime.frame_share = frame_share;
  internal::runtime.jittered = jittered;
  renodx::utils::pipeline::RegisterOnInitCallback(internal::OnInitPipeline);
  renodx::utils::pipeline::RegisterOnDestroyCallback(internal::OnDestroyPipeline);
  for (const uint32_t hash : hashes) {
    renodx::utils::command_action::Register(internal::OnDraw, {.shader_hash = hash,
                                                               .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW
                                                                                | renodx::utils::command_action::COMMAND_TYPE_INDIRECT});
  }
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(internal::OnDraw);
  renodx::utils::pipeline::UnregisterOnInitCallback(internal::OnInitPipeline);
  renodx::utils::pipeline::UnregisterOnDestroyCallback(internal::OnDestroyPipeline);
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.shaders.clear();
  internal::runtime.constants.Reset();
  internal::runtime.device.Reset();
}

}  // namespace twattila::particle_size
