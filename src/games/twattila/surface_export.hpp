/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "./dxbc.hpp"

// The surface of a solid thing the game lights in its own draw, after the G-buffer (Attila's ropes and nets), written by
// that draw into targets of its own: Ray Reconstruction's guides are then of the surface its depth and motion are of, not
// of the ground behind [NV: RTXDI FullSample's geometry draw writes its material as targets, RasterizedGBuffer.hlsl:119-125;
// DLSS-RR Integration Guide 310.9.16 3.4.1: normal, depth and albedos of one surface]. The game's own output is as before.
namespace twattila::surface_export {

// SV_Target1-4 (a solid draw of these has one target of its own; 6 and 7 are the motion's, dxbc.hpp).
constexpr uint32_t FIRST_TARGET = 1;
enum Target : size_t {
  NORMAL,    // xyz: the world normal; w: the gloss (as the G-buffer's channel 1 without its scale)
  ALBEDO,    // rgb: the diffuse colour; a: the reflectance (the G-buffer's channel 2)
  SPECULAR,  // rgb: the specular colour (the G-buffer's channel 3)
  DEPTH,     // the draw's own depth, NOT_DRAWN where it drew nothing
  TARGETS
};
static_assert(FIRST_TARGET + TARGETS <= dxbc::MOTION_TARGET);
constexpr std::array<DXGI_FORMAT, TARGETS> FORMATS = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
                                                      DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R32_FLOAT};
constexpr float NOT_DRAWN = -1.f;  // no depth

// A component of a temporary register.
struct Value {
  uint32_t reg = 0;
  uint32_t first_component = 0;
};
// A game pixel shader that lights its own surface: its bytes (the container's checksum over them) and where its material
// is complete and not yet lit (a token of its program), with the registers that hold it there.
struct Shader {
  std::array<uint32_t, 4> checksum = {};
  size_t token = 0;
  uint32_t normal = 0;
  uint32_t normal_first = 0;  // the component its x is in (y and z after it)
  uint32_t albedo = 0;
  uint32_t albedo_blue = 2;  // the component its blue is in (red and green x and y)
  uint32_t specular = 0;
  Value gloss;
  Value reflectance;
};
// 0xDF98CBDF, ropes and nets: drawn without blending, with depth, into a texture the game then lays over the lit scene.
// At the token: `add r4.xyz, v1.xyzx, -cb0[0].xyzx`, its first instruction of the lighting (the way to the eye).
// After it its Shader Model 4.1 twin 0xB9B8931C (the same registers) and 4.0 twin 0x330D72E3 (its own), then The Dawnless Days'
// builds of the three (0x6C661E5D, 0x4EEF7085, 0x6C704B8B) at the same instruction.
constexpr std::array<Shader, 6> SHADERS = {{
    {.checksum = {0x2C36AE43u, 0x6E5EBF16u, 0x97806E45u, 0xB9FA7988u},
     .token = 1324,
     .normal = 3,
     .albedo = 1,
     .specular = 2,
     .gloss = {.reg = 0, .first_component = 0},
     .reflectance = {.reg = 0, .first_component = 1}},
    {.checksum = {0xE6BA2EDAu, 0x9EF063F6u, 0xC2C488BCu, 0x158C5D44u},
     .token = 1308,
     .normal = 3,
     .albedo = 1,
     .specular = 2,
     .gloss = {.reg = 0, .first_component = 0},
     .reflectance = {.reg = 0, .first_component = 1}},
    {.checksum = {0x4995A878u, 0xE47DB22Bu, 0x55EE9F0Bu, 0x21BB79A2u},
     .token = 1307,
     .normal = 1,
     .albedo = 0,
     .albedo_blue = 3,
     .specular = 2,
     .gloss = {.reg = 3, .first_component = 0},
     .reflectance = {.reg = 0, .first_component = 2}},
    {.checksum = {0x7BB056F8u, 0x89DA229Cu, 0x70E56FFDu, 0x9DEA59DFu},
     .token = 1281,
     .normal = 3,
     .albedo = 1,
     .specular = 2,
     .gloss = {.reg = 0, .first_component = 0},
     .reflectance = {.reg = 0, .first_component = 1}},
    {.checksum = {0x92F5CB0Eu, 0xC0E2048Eu, 0xCF81376Cu, 0xDC6188B5u},
     .token = 1267,
     .normal = 3,
     .albedo = 1,
     .specular = 2,
     .gloss = {.reg = 0, .first_component = 0},
     .reflectance = {.reg = 0, .first_component = 1}},
    {.checksum = {0x15DA2BEBu, 0x8F53DDECu, 0x46031F07u, 0xBB88B79Au},
     .token = 1266,
     .normal = 2,
     .normal_first = 1,
     .albedo = 0,
     .albedo_blue = 3,
     .specular = 1,
     .gloss = {.reg = 2, .first_component = 0},
     .reflectance = {.reg = 0, .first_component = 2}},
}};

// `code` with its surface in SV_Target1-4 too, written before any lighting; empty: none of SHADERS.
inline std::vector<uint8_t> AddTargets(std::span<const uint8_t> code) {
  std::array<uint32_t, 4> checksum = {};
  if (code.size() < 20) return {};
  std::memcpy(checksum.data(), code.data() + 4, sizeof(checksum));
  const auto shader = std::ranges::find(SHADERS, checksum, &Shader::checksum);
  if (shader == SHADERS.end()) return {};
  dxbc::Program program = dxbc::Read(code);
  const size_t input_chunk = dxbc::internal::FindChunk(code, program, "ISGN");
  const size_t output_chunk = dxbc::internal::FindChunk(code, program, "OSGN");
  if (input_chunk == program.offsets.size() || output_chunk == program.offsets.size()) return {};
  std::vector<dxbc::internal::Element> inputs;
  std::vector<dxbc::internal::Element> outputs;
  if (!dxbc::internal::ReadElements(code, program, input_chunk, &inputs)
      || !dxbc::internal::ReadElements(code, program, output_chunk, &outputs)) {
    return {};
  }
  constexpr uint32_t POSITION = 1;  // D3D_NAME_POSITION
  const auto position = std::ranges::find(inputs, POSITION, &dxbc::internal::Element::system_value);
  if (position == inputs.end() || outputs.size() != 1) return {};
  position->rw_mask |= 0x4;
  constexpr std::array<uint8_t, TARGETS> MASKS = {0xF, 0xF, 0x7, 0x1};
  for (uint32_t target = 0; target < TARGETS; ++target) {
    dxbc::internal::Element output = outputs.front();
    output.index = FIRST_TARGET + target;
    output.reg = FIRST_TARGET + target;
    output.mask = MASKS[target];
    output.rw_mask = static_cast<uint8_t>(0xF & ~MASKS[target]);
    outputs.push_back(output);
  }

  // Operands with 4 components and a 1D immediate index: a mask (destinations) or a swizzle (sources).
  constexpr uint32_t TEMP = 0;
  constexpr uint32_t INPUT = 1;
  constexpr uint32_t OUTPUT = 2;
  const auto masked = [](uint32_t type, uint32_t mask) { return 2u | (mask << 4) | (type << 12) | (1u << 20); };
  const auto swizzled = [](uint32_t type, uint32_t x, uint32_t y, uint32_t z, uint32_t w) {
    return 2u | (1u << 2) | ((x | (y << 2) | (z << 4) | (w << 6)) << 4) | (type << 12) | (1u << 20);
  };
  std::vector<uint32_t> surface;
  const auto move = [&](uint32_t target, uint32_t mask, uint32_t source, uint32_t reg) {
    surface.insert(surface.end(), {dxbc::OP_MOV | (5u << 24), masked(OUTPUT, mask), FIRST_TARGET + target, source, reg});
  };
  const auto colour = swizzled(TEMP, 0, 1, 2, 0);
  const auto single = [&](uint32_t component) { return swizzled(TEMP, component, component, component, component); };
  move(NORMAL, 0x7, swizzled(TEMP, shader->normal_first, shader->normal_first + 1, shader->normal_first + 2, shader->normal_first), shader->normal);
  move(NORMAL, 0x8, single(shader->gloss.first_component), shader->gloss.reg);
  move(ALBEDO, 0x7, swizzled(TEMP, 0, 1, shader->albedo_blue, 0), shader->albedo);
  move(ALBEDO, 0x8, single(shader->reflectance.first_component), shader->reflectance.reg);
  move(SPECULAR, 0x7, colour, shader->specular);
  move(DEPTH, 0x1, swizzled(INPUT, 2, 2, 2, 2), position->reg);
  std::vector<uint32_t>& tokens = program.tokens;
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(shader->token), surface.begin(), surface.end());

  // dcl_input_ps_siv linear noperspective v#.z, position; dcl_output o#: before the first instruction.
  constexpr uint32_t LINEAR_NOPERSPECTIVE = 4;
  std::vector<uint32_t> declarations = {dxbc::OP_DCL_INPUT_PS_SIV | (LINEAR_NOPERSPECTIVE << 11) | (4u << 24),
                                        masked(INPUT, 0x4), position->reg, POSITION};
  for (uint32_t target = 0; target < TARGETS; ++target) {
    declarations.insert(declarations.end(),
                        {dxbc::OP_DCL_OUTPUT | (3u << 24), masked(OUTPUT, MASKS[target]), FIRST_TARGET + target});
  }
  size_t temps_at = 0;
  const size_t first_instruction = dxbc::internal::FirstInstruction(tokens, &temps_at);
  if (first_instruction == 0) return {};
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(first_instruction), declarations.begin(), declarations.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::internal::ReplaceChunks(code, program, input_chunk, output_chunk, inputs, outputs);
}

}  // namespace twattila::surface_export
