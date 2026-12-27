/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <span>
#include <utility>
#include <vector>

#include <embed/shaders.h>

#include "./dxbc.hpp"
#include "./forward_rows.h"

// The light of what the game draws half see-through after the lighting (forward_rows.h BLENDED, and LEAF: leaves and grass with Alpha Blend):
// such a thing has no rays of its own, it borrows the light of a solid pixel at or near it, sun, sky, bounce, torches and reflection in one
// [NV: RTX Remix composite_alpha_blend.comp.slang:88-276]. borrowed_light.ps_4_0.hlsl looks for that pixel; here its program goes into the
// game's own one, which lays the thing over the scene as ever: with its alpha, in its order, under its fog.
namespace twattila::borrowed_light {

// borrowed_light.ps_4_0.hlsl's: the ground's depth, normal, diffuse light and shine from here on, RTX Remix's noise behind them, and its constants.
// Not 12: view_share.hpp binds the render scale's share there at the leaves' same draws.
constexpr UINT VIEWS_SLOT = 100;
constexpr UINT GROUND_VIEWS = 4;
constexpr UINT VIEWS = GROUND_VIEWS + 1;
constexpr UINT CONSTANTS_SLOT = 13;
struct Constants {
  std::array<std::array<float, 4>, dxbc::FACE_ROWS> pixel_ways = {};
  std::array<float, 2> view_depth = {};
  std::array<uint32_t, 2> view_size = {};  // 0: nothing to borrow, the draw is the game's
  uint32_t frame = 0;
  uint32_t ground_flags = 0;  // borrowed_ground.cs_5_0.hlsl's alone, as the two last
  uint32_t asks_blue_noise = 0;
  float reflection_occlusion = 1.f;
  std::array<float, 4> eye = {};
};
static_assert(sizeof(Constants) == 96);

// `code` with the borrowed light in place of its sun light, ambient light and reflection wherever a pixel to borrow from is found, and with
// those as they are where none is [OURS OP-582: exactly RTX Remix's light volume at the thing's own place (composite_alpha_blend.comp.slang:260-269)
// is not there before the smoke's store has one]; empty: not `row`'s program.
inline std::vector<uint8_t> AddBorrowedLight(std::span<const uint8_t> code, const forward_rows::Row& row) {
  namespace dx = dxbc::internal;
  constexpr uint32_t OPERAND_CONSTANT_BUFFER = 8;
  dx::OpenShader shader;
  if (code.size() < 20 || std::memcmp(row.checksum.data(), code.data() + 4, sizeof(row.checksum)) != 0 || row.row_class == forward_rows::RowClass::SOLID || !dx::Open(code, dx::PIXEL_PROGRAM, &shader)) return {};
  const auto position = std::ranges::find(shader.inputs, dx::VALUE_POSITION, &dx::Element::system_value);
  dx::OpenShader search;
  if (position == shader.inputs.end() || shader.temps_at == 0 || !dx::Open(__borrowed_light, dx::PIXEL_PROGRAM, &search) || search.temps_at == 0) return {};
  position->rw_mask |= 0xF;
  std::vector<uint32_t>& tokens = shader.program.tokens;

  // Registers of our own: the thing's normal; its diffuse colour and reflectance; what the search hands out (SV_Target0 and 1, the first's w
  // says whether it found any); the sun's colour that is left; one for sums. The search's own stand behind them.
  const uint32_t normal = tokens[shader.temps_at];
  const uint32_t albedo = normal + 1;
  const uint32_t diffuse = normal + 2;
  const uint32_t shine = normal + 3;
  const uint32_t sun = normal + 4;
  const uint32_t sums = normal + 5;
  const uint32_t search_registers = normal + 6;

  struct Edit {
    size_t token = 0;
    size_t removed = 0;
    std::vector<uint32_t> instructions;
  };
  std::vector<Edit> edits;  // of two at one token the later one's instructions run first

  std::vector<uint32_t>& found = search.program.tokens;
  const size_t found_end = found.size() - 1;
  if ((found[found_end] & 0x7FF) != dxbc::OP_RET) return {};
  for (size_t at = search.first_instruction; at < found_end; at += dxbc::Length(found, at)) {
    const size_t end = at + dxbc::Length(found, at);
    dxbc::Operand operand;
    for (size_t next = dx::FirstOperand(found, at); next < end; next += operand.length) {
      if (dxbc::ParseOperand(found, next, end, &operand) == 0) return {};
      const auto move_to = [&](uint32_t type, uint32_t reg) {
        found[operand.at] = (found[operand.at] & ~(0xFFu << 12)) | (type << 12);
        found[operand.at + operand.length - 1] = reg;  // its one index
      };
      if (operand.type == dx::OPERAND_TEMP) {
        move_to(dx::OPERAND_TEMP, search_registers + operand.index[0]);
      } else if (operand.type == dx::OPERAND_OUTPUT) {
        move_to(dx::OPERAND_TEMP, diffuse + operand.index[0]);
      } else if (operand.type == dx::OPERAND_INPUT) {
        if (operand.index[0] == 0) {
          move_to(dx::OPERAND_INPUT, position->reg);
        } else {
          move_to(dx::OPERAND_TEMP, normal);
        }
      }
    }
  }
  edits.push_back({.token = row.ambient, .instructions = {found.begin() + static_cast<std::ptrdiff_t>(search.first_instruction), found.begin() + static_cast<std::ptrdiff_t>(found_end)}});

  const auto keep = [&edits](const forward_rows::Value& value, std::array<uint32_t, 2> to) {
    const auto part = [&value](uint32_t lane) { return (uint32_t{value.swizzle} >> (2 * lane)) & 3u; };
    dx::Instructions move;
    move.Emit(dxbc::OP_MOV, to, {dx::Temporary(value.reg, {part(0), part(1), part(2), part(3)})});
    edits.push_back({.token = value.token, .instructions = std::move(move.code)});
  };
  keep(row.normal, dx::Into(normal, 0x7));
  keep(row.albedo, dx::Into(albedo, 0x7));
  keep(row.reflectance, dx::Into(albedo, 0x8));

  // The light's two reads of the sun's colour (the fog's own one stays): from our register.
  dx::Instructions light;
  for (const uint16_t site : row.sun) {
    const size_t end = site + dxbc::Length(tokens, site);
    if (end > tokens.size()) return {};
    dxbc::Operand operand;
    size_t next = dx::FirstOperand(tokens, site);
    while (next < end && dxbc::ParseOperand(tokens, next, end, &operand) != 0 && operand.type != OPERAND_CONSTANT_BUFFER) next += operand.length;
    if (next >= end || operand.length != 3 || operand.type != OPERAND_CONSTANT_BUFFER || operand.mode != 1) return {};
    if (light.code.empty()) {
      const dx::Source colour = {2u | (1u << 2) | (0xE4u << 4) | (OPERAND_CONSTANT_BUFFER << 12) | (2u << 20), operand.index[0], operand.index[1]};
      light.Emit(dxbc::OP_MOVC, dx::Into(sun, 0x7), {dx::Temporary(diffuse, dx::W), dx::Number(0.f), colour});
    }
    std::vector<uint32_t> read(tokens.begin() + site, tokens.begin() + static_cast<std::ptrdiff_t>(end));
    const auto from = read.begin() + static_cast<std::ptrdiff_t>(operand.at - site);
    *from = 2u | (1u << 2) | (operand.select << 4) | (dx::OPERAND_TEMP << 12) | (1u << 20);
    *(from + 1) = sun;
    read.erase(from + 2);
    read.front() -= 1u << 24;
    edits.push_back({.token = site, .removed = end - site, .instructions = std::move(read)});
  }

  // The game's ambient light and reflection stand in one register at the end of the reflection's branch.
  size_t last = 0;
  size_t end = row.environment;
  for (uint32_t branches = 0; end < tokens.size(); end += dxbc::Length(tokens, end)) {
    const uint32_t opcode = tokens[end] & 0x7FF;
    if (opcode == dxbc::OP_ENDIF && branches == 0) break;
    branches += (opcode == dxbc::OP_IF ? 1 : 0);
    branches -= (opcode == dxbc::OP_ENDIF ? 1 : 0);
    last = end;
  }
  dxbc::Operand ambient;
  if (row.environment == 0 || end >= tokens.size() || (tokens[last] & 0x7FF) != dxbc::OP_MAD || dxbc::ParseOperand(tokens, dx::FirstOperand(tokens, last), end, &ambient) == 0
      || ambient.type != dx::OPERAND_TEMP || (ambient.select != 0x7 && ambient.select != 0xE)) return {};
  light.Emit(dxbc::OP_ADD, dx::Into(sums, 0x8), {dx::Number(1.f), dx::Temporary(albedo, dx::W, dx::MODIFIER_NEGATED)});
  light.Emit(dxbc::OP_MUL, dx::Into(sums, 0x7), {dx::Temporary(albedo, dx::XYZ), dx::Temporary(sums, dx::W)});
  light.Emit(dxbc::OP_MAD, dx::Into(sums, 0x7), {dx::Temporary(sums, dx::XYZ), dx::Temporary(diffuse, dx::XYZ), dx::Temporary(shine, dx::XYZ)});
  const std::array<uint32_t, 4> colours = (ambient.select == 0x7 ? dx::XYZ : std::array<uint32_t, 4>{0, 0, 1, 2});
  light.Emit(dxbc::OP_MOVC, dx::Into(ambient.index[0], ambient.select), {dx::Temporary(diffuse, dx::W), dx::Temporary(sums, colours), dx::Temporary(ambient.index[0], dx::XYZW)});
  edits.push_back({.token = end + dxbc::Length(tokens, end), .instructions = std::move(light.code)});

  // From the last place up, so that the record's tokens stay right.
  std::ranges::stable_sort(edits, std::ranges::greater{}, &Edit::token);
  for (const auto& edit : edits) {
    const auto at = tokens.begin() + static_cast<std::ptrdiff_t>(edit.token);
    tokens.insert(tokens.erase(at, at + static_cast<std::ptrdiff_t>(edit.removed)), edit.instructions.begin(), edit.instructions.end());
  }
  tokens[shader.temps_at] += (search_registers - normal) + found[search.temps_at];
  std::vector<uint32_t> declarations;
  for (size_t at = 2; at < search.first_instruction; at += dxbc::Length(found, at)) {
    const uint32_t opcode = found[at] & 0x7FF;
    if (opcode != dxbc::OP_DCL_RESOURCE && opcode != dxbc::OP_DCL_CONSTANT_BUFFER) continue;
    declarations.insert(declarations.end(), found.begin() + static_cast<std::ptrdiff_t>(at), found.begin() + static_cast<std::ptrdiff_t>(at + dxbc::Length(found, at)));
  }
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(shader.first_instruction), declarations.begin(), declarations.end());
  if (!dx::ReadPosition(&tokens, position->reg, 0xF)) return {};
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dx::ReplaceChunks(code, shader.program, shader.input_chunk, shader.output_chunk, shader.inputs, shader.outputs);
}

}  // namespace twattila::borrowed_light
