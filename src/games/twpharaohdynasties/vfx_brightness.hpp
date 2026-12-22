/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "../twattila/dxbc.hpp"

// VFX Brightness and Fire Brightness on every permutation the game ships: its own pixel shader as it creates it with one
// `mad colour.xyz, colour, slider - 1, colour` (Troy's form, twtroy/vfx_brightness.hpp) and cb7 declared. The addon binds cb7
// for the draw; 0 there (a slider at 1, SDR) or no buffer: the game's colour, to the bit.
// The seven point lights, the torches and the fires our own files replace (shaders/pointlight01-07, fire02, particlelight00:
// they read the rays' shadows too) take Fire Brightness there.
// test/tw_pharaoh part 9: every hash here patched as described, and drawn on the GPU against the game's.
namespace twpharaohdynasties::vfx_brightness {

enum class Kind : uint8_t {
  PARTICLE,  // the lit particles: after their lighting, before their fog; cb7[0].x
  LIGHT,     // the point lights' light: before its max with 0; cb7[0].y
};

struct Shader {
  uint32_t hash = 0;
  Kind kind = Kind::PARTICLE;
};

constexpr std::array<Shader, 53> SHADERS = {{
    {0x3F1B86E1, Kind::PARTICLE},  // ps_main_high_quality: shadows, baked only, none, shader model 4.1
    {0x9DB92B1E, Kind::PARTICLE},
    {0xC5037D2E, Kind::PARTICLE},
    {0xC33E3C68, Kind::PARTICLE},
    {0x740B2536, Kind::PARTICLE},  // ps_main_high_quality_ms (the game's MSAA), the same four
    {0x9D4E637C, Kind::PARTICLE},
    {0x2E620275, Kind::PARTICLE},
    {0xC4CBFC2D, Kind::PARTICLE},
    {0xE8524BB1, Kind::PARTICLE},  // ps_main: shader model 5, 4.1
    {0xD631B8D4, Kind::PARTICLE},
    {0x087B47A4, Kind::LIGHT},
    {0x0A910C43, Kind::LIGHT},
    {0x206C4F63, Kind::LIGHT},
    {0x29361121, Kind::LIGHT},
    {0x3202F8EF, Kind::LIGHT},
    {0x34E1BD6B, Kind::LIGHT},
    {0x441B713B, Kind::LIGHT},
    {0x44DBCEFD, Kind::LIGHT},
    {0x4DEEE1DA, Kind::LIGHT},
    {0x4E946197, Kind::LIGHT},
    {0x4F478673, Kind::LIGHT},
    {0x51819573, Kind::LIGHT},
    {0x53F472E8, Kind::LIGHT},
    {0x550BF176, Kind::LIGHT},
    {0x57FFBE1D, Kind::LIGHT},
    {0x5BDA33E6, Kind::LIGHT},
    {0x653058C7, Kind::LIGHT},
    {0x71167714, Kind::LIGHT},
    {0x71B4C39F, Kind::LIGHT},
    {0x7DBFDF9B, Kind::LIGHT},
    {0x8438A3AB, Kind::LIGHT},
    {0x9DE95CD8, Kind::LIGHT},
    {0x9F8C3F81, Kind::LIGHT},
    {0xA0428EC1, Kind::LIGHT},
    {0xA4DBEB4F, Kind::LIGHT},
    {0xA6257665, Kind::LIGHT},
    {0xB19FACBD, Kind::LIGHT},
    {0xB4B62A5A, Kind::LIGHT},
    {0xBF2ED3A0, Kind::LIGHT},
    {0xCA8AA163, Kind::LIGHT},
    {0xCE13831C, Kind::LIGHT},
    {0xCF1BD600, Kind::LIGHT},
    {0xD435F0DD, Kind::LIGHT},
    {0xD6CA7652, Kind::LIGHT},
    {0xD78D054E, Kind::LIGHT},
    {0xDC52F36D, Kind::LIGHT},
    {0xDCE44DF1, Kind::LIGHT},
    {0xDE2C4069, Kind::LIGHT},
    {0xDF1B4789, Kind::LIGHT},
    {0xEC41B079, Kind::LIGHT},
    {0xED765A5D, Kind::LIGHT},
    {0xF3C2C996, Kind::LIGHT},
    {0xFA317879, Kind::LIGHT},
}};

// Free in all of them (they read cb0-cb5); 12 is the render scale's, 13 the add-on's, 8 Particle Resolution's on these draws
// (twattila/particle_layer.hpp).
constexpr uint32_t SLOT = 7;

// `code` with the brightness in. Empty: the place was not found once.
inline std::vector<uint8_t> Patch(std::span<const uint8_t> code, Kind kind) {
  namespace dxbc = twattila::dxbc;
  constexpr uint32_t OPCODE_MASK = 0x7FF;
  constexpr uint32_t FOG_BIT = 0x40000000;
  // rC.xyz (mask), rC.xyzx (swizzle), o0.xyz (mask), cb7[0].xxxx / .yyyy (swizzle, immediate indices), l(x) and l(x, y, z, w).
  constexpr uint32_t TEMP_XYZ = 0x00100072;
  constexpr uint32_t TEMP_XYZX = 0x00100246;
  constexpr uint32_t OUTPUT_XYZ = 0x00102072;
  constexpr uint32_t CONSTANT_XXXX = 0x00208006;
  constexpr uint32_t CONSTANT_YYYY = 0x00208556;
  constexpr uint32_t IMMEDIATE_SCALAR = 0x00004001;
  constexpr uint32_t IMMEDIATE_VECTOR = 0x00004002;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  size_t temps_at = 0;
  size_t insert_at = 0;
  uint32_t colour = 0;
  size_t last_colour = 0;  // the last mad rC.xyz with only endif, else and and between it and here
  size_t previous = 0;
  for (size_t at = 2; at < tokens.size();) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    const uint32_t opcode = tokens[at] & OPCODE_MASK;
    size_t found_at = 0;
    if (opcode == dxbc::OP_DCL_TEMPS) {
      temps_at = at;
    } else if (opcode == dxbc::OP_DCL_CONSTANT_BUFFER && tokens[at + 2] == SLOT) {
      return {};
    } else if (kind == Kind::PARTICLE && opcode == dxbc::OP_AND && length == 7 && tokens[at + 5] == IMMEDIATE_SCALAR
               && tokens[at + 6] == FOG_BIT) {
      // and rA.x, rB.w, g_draw_flags.x; and rA.x, rA.x, l(0x40000000): the fog's test, the colour written right before it.
      if (last_colour == 0 || (tokens[previous] & OPCODE_MASK) != dxbc::OP_AND) return {};
      found_at = previous;
      colour = tokens[last_colour + 2];
    } else if (kind == Kind::LIGHT && opcode == dxbc::OP_MAX && length == 10 && tokens[at + 1] == OUTPUT_XYZ && tokens[at + 2] == 0
               && tokens[at + 3] == TEMP_XYZX && tokens[at + 5] == IMMEDIATE_VECTOR) {
      // max o0.xyz, rC.xyzx, l(0, 0, 0, 0)
      found_at = at;
      colour = tokens[at + 4];
    }
    if (found_at != 0) {
      if (insert_at != 0) return {};
      insert_at = found_at;
    }
    if (opcode == dxbc::OP_MAD && tokens[at + 1] == TEMP_XYZ) {
      last_colour = at;
    } else if (opcode != dxbc::OP_ENDIF && opcode != dxbc::OP_ELSE && opcode != dxbc::OP_AND) {
      last_colour = 0;
    }
    previous = at;
    at += length;
  }
  if (temps_at == 0 || insert_at == 0) return {};
  const std::array<uint32_t, 10> brightness = {
      dxbc::OP_MAD | (10u << 24), TEMP_XYZ, colour, TEMP_XYZX, colour, (kind == Kind::PARTICLE ? CONSTANT_XXXX : CONSTANT_YYYY), SLOT, 0,
      TEMP_XYZX, colour};
  constexpr auto DECLARATION = dxbc::ConstantBufferDeclaration(SLOT, 1);
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(insert_at), brightness.begin(), brightness.end());
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(temps_at), DECLARATION.begin(), DECLARATION.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, program);
}

}  // namespace twpharaohdynasties::vfx_brightness
