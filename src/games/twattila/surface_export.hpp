/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <span>
#include <utility>
#include <vector>

#include "./dxbc.hpp"
#include "./forward_rows.h"

// The surface of a solid thing the game lights in its own draw, after the G-buffer (what fades), written by
// that draw into targets of its own: Ray Reconstruction's guides are then of the surface its depth and motion are of, not
// of the ground behind [NV: RTXDI FullSample's geometry draw writes its material as targets, RasterizedGBuffer.hlsl:119-125;
// DLSS-RR Integration Guide 310.9.16 3.4.1: normal, depth and albedos of one surface]. The game's own output is as before.
namespace twattila::surface_export {

// SV_Target1 and 2 (a solid draw of these has one target of its own; 5 to 7 are the motion's, dxbc.hpp), packed as NVIDIA packs hers
// [NV: RTXDI FullSample RasterizedGBuffer.hlsl:205-208, Donut packing.hlsli:28-96]; forward_surface.hlsli reads them.
constexpr uint32_t FIRST_TARGET = 1;
enum Target : size_t {
  MATERIAL,  // the normal and the triangle's (octahedra), the diffuse colour (11, 11, 10 bits), the specular colour and roughness (8 bits, gamma 2.2)
  DRAWN,     // the draw's own depth, its bits; in 16 bits the light the fog lets through, in 8 the reflectance, in 8 the alpha the draw writes
  TARGETS
};
static_assert(FIRST_TARGET + TARGETS <= dxbc::FACE_TARGET);
constexpr std::array<DXGI_FORMAT, TARGETS> FORMATS = {DXGI_FORMAT_R32G32B32A32_UINT, DXGI_FORMAT_R32G32_UINT};
constexpr float NOT_DRAWN = 0.f;  // DRAWN's depth where nothing was drawn: the camera's near plane, on which nothing stands

// The ordinary rigid material while it fades (spent arrows, javelins and stones, siege engines), with its Shader Model 4 twins, then The
// Dawnless Days' builds of the three. The other rows take part once their light is ours.
constexpr std::array<uint32_t, 6> FADING_RIGID = {0xDF98CBDF, 0x330D72E3, 0xB9B8931C, 0x6C661E5D, 0x6C704B8B, 0x4EEF7085};
// Far soldiers' flat pictures: upright cards that turn to the camera's place, lit by the camera's own backward axis. The plane their depth
// lies in is their triangle's, written as any other's [NV: RTXDI FullSample RasterizedGBuffer.hlsl:146-147, :208, no exception for a card].
constexpr uint32_t FLAT_SOLDIER = 0x96FA7D8D;

// Where the solid shaders have the game's lighting (lighting_VS_PS, its ambient cube in it).
constexpr uint32_t LightingSlot(uint32_t shader) { return shader == FLAT_SOLDIER ? 2 : 1; }

inline bool SwitchedOn(const char* name) {
  std::array<char, 2> value = {};
  return GetEnvironmentVariableA(name, value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '1';
}
// RENODX_TW_FORWARD_LIGHT=1: every solid row's surface and light, off until its bars have passed under each denoiser.
inline bool Asked() { return SwitchedOn("RENODX_TW_FORWARD_LIGHT"); }
// RENODX_TW_BORROWED_LIGHT=1: the light that half see-through things borrow (borrowed_draws.hpp), with the solid things' switch off or on. Off until
// a pixel that finds no ground has the smoke store's light (R-3372, 4c). The torches' light then comes in two parts (dlaa_bridge.h RT_DI_PARTS).
inline bool BorrowAsked() { return SwitchedOn("RENODX_TW_BORROWED_LIGHT"); }

// The record of a game's pixel shader, by its own checksum; null: none.
inline const forward_rows::Row* FindRow(std::span<const uint8_t> code) {
  std::array<uint32_t, 4> checksum = {};
  if (code.size() < 20) return nullptr;
  std::memcpy(checksum.data(), code.data() + 4, sizeof(checksum));
  const auto row = std::ranges::find(forward_rows::ROWS, checksum, &forward_rows::Row::checksum);
  return (row != forward_rows::ROWS.end() ? &*row : nullptr);
}

// Whether a row's solid draws write their surface.
inline bool Exports(const forward_rows::Row& row) {
  return row.row_class == forward_rows::RowClass::SOLID && (Asked() || std::ranges::find(FADING_RIGID, row.hash) != FADING_RIGID.end());
}

// The record of a game's pixel shader whose solid draws write their surface; null: another's, the interface's own figures too.
inline const forward_rows::Row* ExportRow(std::span<const uint8_t> code) {
  const auto* row = FindRow(code);
  return (row != nullptr && Exports(*row) ? row : nullptr);
}

// Those rows' shaders.
inline std::vector<uint32_t> Shaders() {
  std::vector<uint32_t> hashes;
  for (const auto& row : forward_rows::ROWS) {
    if (Exports(row)) hashes.push_back(row.hash);
  }
  return hashes;
}

// `code` with its surface in SV_Target1 and 2 too, each value kept where the program has finished it; empty: not `row`'s program, or one
// without a target.
inline std::vector<uint8_t> AddTargets(std::span<const uint8_t> code, const forward_rows::Row& row) {
  namespace dx = dxbc::internal;
  dx::OpenShader shader;
  if (code.size() < 20 || std::memcmp(row.checksum.data(), code.data() + 4, sizeof(row.checksum)) != 0 || row.row_class == forward_rows::RowClass::LEAF || !dx::Open(code, dx::PIXEL_PROGRAM, &shader)) return {};
  const auto position = std::ranges::find(shader.inputs, dx::VALUE_POSITION, &dx::Element::system_value);
  if (position == shader.inputs.end() || shader.outputs.size() != 1 || shader.temps_at == 0) return {};
  position->rw_mask |= 0xF;
  constexpr std::array<uint8_t, TARGETS> MASKS = {0xF, 0x3};
  std::vector<uint32_t>& tokens = shader.program.tokens;
  for (uint32_t target = 0; target < TARGETS; ++target) {
    dx::Element output = shader.outputs.front();
    output.index = FIRST_TARGET + target;
    output.component_type = dx::TYPE_UINT;
    output.reg = FIRST_TARGET + target;
    output.mask = MASKS[target];
    output.rw_mask = static_cast<uint8_t>(0xF & ~MASKS[target]);
    shader.outputs.push_back(output);
  }

  // Registers of our own: the normal; the diffuse colour and reflectance; the specular colour and roughness; the fog in x and the draw's
  // alpha in w; two for sums.
  const uint32_t normal = tokens[shader.temps_at];
  const uint32_t albedo = normal + 1;
  const uint32_t specular = normal + 2;
  const uint32_t fog_alpha = normal + 3;
  const uint32_t sums = normal + 4;
  constexpr uint32_t OWN_REGISTERS = 6;
  std::vector<std::pair<size_t, std::vector<uint32_t>>> added;
  // `missing`: what a program without the value stands for [96FA7D8D, far soldiers' flat pictures: what its G-buffer sibling ACAE1C55
  // writes: gloss 0, reflectance 0, white].
  const auto keep = [&](const forward_rows::Value& value, std::array<uint32_t, 2> to, float missing) {
    dx::Instructions move;
    if (value.token == 0) {
      move.Emit(dxbc::OP_MOV, to, {dx::Number(missing)});
    } else {
      const auto part = [&](uint32_t lane) { return (uint32_t{value.swizzle} >> (2 * lane)) & 3u; };
      move.Emit(dxbc::OP_MOV, to, {dx::Temporary(value.reg, {part(0), part(1), part(2), part(3)})});
    }
    added.emplace_back((value.token != 0 ? size_t{value.token} : shader.first_instruction), std::move(move.code));
  };
  keep(row.normal, dx::Into(normal, 0x7), 0.f);
  keep(row.albedo, dx::Into(albedo, 0x7), 0.f);
  keep(row.reflectance, dx::Into(albedo, 0x8), 0.f);
  keep(row.specular, dx::Into(specular, 0x7), 1.f);
  keep(row.roughness, dx::Into(specular, 0x8), 1.f);
  keep(row.fog, dx::Into(fog_alpha, 0x1), 0.f);
  {
    // The instruction that writes SV_Target0.w, into our register.
    const size_t length = dxbc::Length(tokens, row.alpha);
    if (length == 0 || row.alpha + length > tokens.size()) return {};
    std::vector<uint32_t> alpha(tokens.begin() + row.alpha, tokens.begin() + static_cast<std::ptrdiff_t>(row.alpha + length));
    const size_t to = dx::FirstOperand(alpha, 0);
    if (((alpha[to] >> 12) & 0xFF) != dx::OPERAND_OUTPUT || alpha[to + 1] != 0) return {};
    alpha[to] = dx::MaskedOperand(dx::OPERAND_TEMP, 0x8);
    alpha[to + 1] = fog_alpha;
    added.emplace_back(size_t{row.alpha}, std::move(alpha));
  }

  const size_t end = tokens.size() - 1;
  if ((tokens[end] & 0x7FF) != dxbc::OP_RET) return {};
  dx::Instructions pack;
  const auto output = [](Target target, uint32_t mask) { return std::array<uint32_t, 2>{dx::MaskedOperand(dx::OPERAND_OUTPUT, mask), FIRST_TARGET + static_cast<uint32_t>(target)}; };
  const auto floats = [](float x, float y, float z, float w) {
    return dx::Numbers({std::bit_cast<uint32_t>(x), std::bit_cast<uint32_t>(y), std::bit_cast<uint32_t>(z), std::bit_cast<uint32_t>(w)});
  };
  pack.EmitOctahedron(normal, sums, sums + 1, output(MATERIAL, 0x1));
  pack.Emit(dxbc::OP_MOV, output(MATERIAL, 0x2), {dx::Number(0.f)});  // WriteFace's place
  pack.Emit(dxbc::OP_MOV | dx::SATURATE, dx::Into(albedo, 0xF), {dx::Temporary(albedo, dx::XYZW)});
  pack.Emit(dxbc::OP_MAD, dx::Into(albedo, 0xF), {dx::Temporary(albedo, dx::XYZW), floats(2047.f, 2047.f, 1023.f, 255.f), dx::Number(0.5f)});
  pack.Emit(dxbc::OP_FTOU, dx::Into(albedo, 0xF), {dx::Temporary(albedo, dx::XYZW)});
  pack.Emit(dxbc::OP_ISHL, dx::Into(albedo, 0xE), {dx::Temporary(albedo, dx::XYZW), dx::Numbers({0u, 11u, 22u, 16u})});
  pack.Emit(dxbc::OP_OR, dx::Into(albedo, 0x1), {dx::Temporary(albedo, dx::X), dx::Temporary(albedo, dx::Y)});
  pack.Emit(dxbc::OP_OR, output(MATERIAL, 0x4), {dx::Temporary(albedo, dx::X), dx::Temporary(albedo, dx::Z)});
  pack.Emit(dxbc::OP_MOV | dx::SATURATE, dx::Into(specular, 0xF), {dx::Temporary(specular, dx::XYZW)});
  pack.Emit(dxbc::OP_LOG, dx::Into(specular, 0xF), {dx::Temporary(specular, dx::XYZW)});
  pack.Emit(dxbc::OP_MUL, dx::Into(specular, 0xF), {dx::Temporary(specular, dx::XYZW), dx::Number(1.f / 2.2f)});
  pack.Emit(dxbc::OP_EXP, dx::Into(specular, 0xF), {dx::Temporary(specular, dx::XYZW)});
  pack.Emit(dxbc::OP_MAD, dx::Into(specular, 0xF), {dx::Temporary(specular, dx::XYZW), dx::Number(255.f), dx::Number(0.5f)});
  pack.Emit(dxbc::OP_FTOU, dx::Into(specular, 0xF), {dx::Temporary(specular, dx::XYZW)});
  pack.Emit(dxbc::OP_ISHL, dx::Into(specular, 0xE), {dx::Temporary(specular, dx::XYZW), dx::Numbers({0u, 8u, 16u, 24u})});
  pack.Emit(dxbc::OP_OR, dx::Into(specular, 0x3), {dx::Temporary(specular, {0, 2, 0, 0}), dx::Temporary(specular, {1, 3, 1, 1})});
  pack.Emit(dxbc::OP_OR, output(MATERIAL, 0x8), {dx::Temporary(specular, dx::X), dx::Temporary(specular, dx::Y)});
  pack.Emit(dxbc::OP_MOV, output(DRAWN, 0x1), {dx::RegisterOperand(dx::OPERAND_INPUT, position->reg, dx::Z)});
  pack.Emit(dxbc::OP_ADD | dx::SATURATE, dx::Into(fog_alpha, 0x1), {dx::Number(1.f), dx::Temporary(fog_alpha, dx::X, dx::MODIFIER_NEGATED)});
  pack.Emit(dxbc::OP_MOV | dx::SATURATE, dx::Into(fog_alpha, 0x8), {dx::Temporary(fog_alpha, dx::W)});
  pack.Emit(dxbc::OP_MAD, dx::Into(fog_alpha, 0x9), {dx::Temporary(fog_alpha, dx::XYZW), floats(65535.f, 0.f, 0.f, 255.f), dx::Number(0.5f)});
  pack.Emit(dxbc::OP_FTOU, dx::Into(fog_alpha, 0x9), {dx::Temporary(fog_alpha, dx::XYZW)});
  pack.Emit(dxbc::OP_ISHL, dx::Into(fog_alpha, 0x8), {dx::Temporary(fog_alpha, dx::W), dx::Source{dxbc::IMMEDIATE_SCALAR, 24u}});
  pack.Emit(dxbc::OP_OR, dx::Into(fog_alpha, 0x1), {dx::Temporary(fog_alpha, dx::X), dx::Temporary(fog_alpha, dx::W)});
  pack.Emit(dxbc::OP_OR, output(DRAWN, 0x2), {dx::Temporary(fog_alpha, dx::X), dx::Temporary(albedo, dx::W)});
  added.emplace_back(end, std::move(pack.code));

  // From the last place up, so that the record's tokens stay right.
  std::ranges::stable_sort(added, std::ranges::greater{}, &std::pair<size_t, std::vector<uint32_t>>::first);
  for (const auto& [token, instructions] : added) {
    tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(token), instructions.begin(), instructions.end());
  }
  tokens[shader.temps_at] += OWN_REGISTERS;
  std::vector<uint32_t> declarations;
  for (uint32_t target = 0; target < TARGETS; ++target) {
    declarations.insert(declarations.end(), {dxbc::OP_DCL_OUTPUT | (3u << 24), dx::MaskedOperand(dx::OPERAND_OUTPUT, MASKS[target]), FIRST_TARGET + target});
  }
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(shader.first_instruction), declarations.begin(), declarations.end());
  if (!dx::ReadPosition(&tokens, position->reg, 0xF)
      || !dx::WriteFace(&tokens, position->reg, 0u, output(MATERIAL, 0x2))) {
    return {};
  }
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dx::ReplaceChunks(code, shader.program, shader.input_chunk, shader.output_chunk, shader.inputs, shader.outputs);
}

}  // namespace twattila::surface_export
