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
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/command_action_fast.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/format.hpp"
#include "../../utils/hash.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "../../utils/state.hpp"
#include "./dxbc.hpp"
#include "./frame_history.hpp"

// The DLSS render scale draws the 3D image into the top-left part of the game's display-size textures. The engine
// reads them right (uv = (vpos + offset) x g_screen_size.zw: the texture's), but many of its shaders then take that uv
// for the view's (as if the view filled the texture): positions rebuilt from the depth (NDC = uv x (2, -2) + (-1, 1)) in
// point lights, decals, fog, water, particles, its AO; and uvs projected back from clip space (x (0.5, -0.5) + 0.5)
// read their textures as if the view filled them. Every pixel shader the game creates is checked (its bytecode):
// - an NDC built from a texture uv (the uv's last writer, followed back, reads camera_VS_PS's g_screen_size or
//   g_render_target_dimensions, or a target size of the shader's own constants: SetTargetSizes): the uv first divided by
//   the view's share of the target;
// - a projected uv that a texture read then takes as its coordinate: multiplied by that share (also one made in two
//   instructions, u = (x + 1) x 0.5 and v = 1 - (y + 1) x 0.5: the grass's terrain distance, at the read);
// - a read of a whole texture (Install's `whole_textures`, by its name: what a half-size pass draws, the AO blur and the
//   water refraction, which draw their whole target while scaled, RegionRead::whole, so they keep their 100% detail):
//   its coordinate divided by the draw's share;
// - what a wave or a heat haze read from a texture adds to such a uv: multiplied by that share, as the uv is.
// The share is cb12 (render_scale: xy the draw's viewport / target, zw the frame's render / display size), bound for
// these shaders' draws while the frame is scaled; unbound it reads 0, which the patch takes as 1 (no change at 100%).
// The addon's own replaced shaders that declare cbuffer render_scale at b12 get it too (render_scale.hlsli).
namespace twattila::view_share {

namespace internal {

using Microsoft::WRL::ComPtr;

constexpr uint32_t SLOT = 12;
using dxbc::OP_DIV, dxbc::OP_EQ, dxbc::OP_FTOU, dxbc::OP_CUSTOMDATA, dxbc::OP_MAD, dxbc::OP_MOV, dxbc::OP_MOVC, dxbc::OP_MUL,
    dxbc::OP_UTOF, dxbc::OP_ITOF, dxbc::OP_MAX, dxbc::OP_RESINFO;
using dxbc::OP_LD, dxbc::OP_SAMPLE, dxbc::OP_SAMPLE_C, dxbc::OP_SAMPLE_C_LZ, dxbc::OP_SAMPLE_L, dxbc::OP_SAMPLE_D,
    dxbc::OP_SAMPLE_B, dxbc::OP_GATHER4, dxbc::OP_GATHER4_C, dxbc::OP_GATHER4_PO, dxbc::OP_GATHER4_PO_C;
using dxbc::OP_DCL_RESOURCE, dxbc::OP_DCL_CONSTANT_BUFFER, dxbc::OP_DCL_TEMPS, dxbc::OP_DCL_GLOBAL_FLAGS;
constexpr uint32_t TYPE_TEMP = 0, TYPE_INPUT = 1, TYPE_IMMEDIATE = 4, TYPE_CONSTANT_BUFFER = 8;
constexpr uint32_t CUSTOMDATA_IMMEDIATE_CONSTANT_BUFFER = 3;
constexpr uint32_t TWO = 0x40000000, MINUS_TWO = 0xC0000000, FOUR = 0x40800000, MINUS_FOUR = 0xC0800000, ONE = 0x3F800000,
                   MINUS_ONE = 0xBF800000, HALF = 0x3F000000, MINUS_HALF = 0xBF000000;

using dxbc::Operand;
using dxbc::ParseOperand;

struct Instruction {
  size_t at = 0;
  size_t length = 0;
  uint32_t opcode = 0;
  std::vector<Operand> operands;
};

inline bool IsDeclaration(uint32_t opcode, uint32_t token) {
  return (opcode >= OP_DCL_RESOURCE && opcode <= OP_DCL_GLOBAL_FLAGS) || (opcode >= 143 && opcode <= 162)
         || (opcode == OP_CUSTOMDATA && (token >> 11) == CUSTOMDATA_IMMEDIATE_CONSTANT_BUFFER);
}

// The camera's registers in a shader (RDEF: camera_VS_PS's slot, g_screen_size / g_render_target_dimensions /
// g_viewport_dimensions), whether it declares render_scale at b12 (the addon's shaders) or any other b12, and its
// textures named in `whole_textures`.
struct Reflection {
  uint32_t camera_slot = UINT32_MAX;
  uint32_t screen = UINT32_MAX;
  uint32_t target = UINT32_MAX;
  uint32_t viewport = UINT32_MAX;
  uint32_t view_projection = UINT32_MAX;  // its first register (4 in all)
  uint32_t projection = UINT32_MAX;
  bool render_scale = false;
  bool slot_taken = false;
  uint64_t whole_slots = 0;  // bit per texture slot
  // A render target's size in another of its constant buffers (SetTargetSizes' names): that buffer's slot, its register.
  uint32_t target_size_slot = UINT32_MAX;
  uint32_t target_size = UINT32_MAX;
};

inline Reflection Reflect(std::span<const uint8_t> code, const dxbc::Program& program,
                          std::span<const std::string> whole_textures = {}, std::span<const std::string> target_sizes = {}) {
  Reflection reflection;
  const auto read = [&](size_t at) {
    uint32_t value = 0;
    if (at + 4 <= code.size()) std::memcpy(&value, code.data() + at, 4);
    return value;
  };
  const auto name_is = [&](size_t at, const char* name) {
    const size_t length = std::strlen(name) + 1;
    return at + length <= code.size() && std::memcmp(code.data() + at, name, length) == 0;
  };
  // The addon's shaders are built without reflection (CMakeLists.txt: /Qstrip_reflect), the game's keep theirs: a shader with
  // no RDEF that declares cb12 is one of the addon's render_scale replacements (render_scale.hlsli). Without this its draws got
  // no cb12 of their own and read whatever b12 another draw left bound (Pharaoh v58: GT-VBAO squeezed into the top-left ninth).
  const bool reflected = std::ranges::any_of(program.offsets, [&](uint32_t offset) {
    return offset + 8 <= code.size() && std::memcmp(code.data() + offset, "RDEF", 4) == 0;
  });
  if (!reflected) {
    const auto& tokens = program.tokens;
    for (size_t at = 2; at < tokens.size();) {
      const size_t length = dxbc::Length(tokens, at);
      if (length == 0) break;
      const uint32_t opcode = tokens[at] & 0x7FF;
      if (!IsDeclaration(opcode, tokens[at])) break;
      if (opcode == OP_DCL_CONSTANT_BUFFER && length >= 3 && tokens[at + 2] == SLOT) reflection.render_scale = true;
      at += length;
    }
  }
  for (const uint32_t offset : program.offsets) {
    if (offset + 8 > code.size() || std::memcmp(code.data() + offset, "RDEF", 4) != 0) continue;
    const size_t data = offset + 8;
    const uint32_t buffers = read(data);
    const size_t buffer_at = data + read(data + 4);
    const uint32_t bindings = read(data + 8);
    const size_t binding_at = data + read(data + 12);
    const uint32_t major = (read(data + 16) >> 8) & 0xFF;
    const size_t variable_size = (major >= 5) ? 40 : 24;
    for (uint32_t index = 0; index < bindings; ++index) {
      const size_t binding = binding_at + 32 * size_t{index};
      const uint32_t type = read(binding + 4);
      const size_t name = data + read(binding);
      const uint32_t slot = read(binding + 20);
      // D3D_SIT_TEXTURE
      if (type == 2 && slot < 64
          && std::ranges::any_of(whole_textures, [&](const std::string& whole) { return name_is(name, whole.c_str()); })) {
        reflection.whole_slots |= uint64_t{1} << slot;
      }
      if (type != 0) continue;  // constant buffers
      // camera_VS_PS (Attila, Rome II, Thrones), camera (Troy, Pharaoh, Warhammer).
      if (name_is(name, "camera_VS_PS") || name_is(name, "camera")) reflection.camera_slot = slot;
      if (slot == SLOT) {
        if (name_is(name, "render_scale")) {
          reflection.render_scale = true;
        } else {
          reflection.slot_taken = true;
        }
      }
    }
    for (uint32_t index = 0; index < buffers; ++index) {
      const size_t buffer = buffer_at + 24 * size_t{index};
      const uint32_t variables = read(buffer + 4);
      const size_t variable_at = data + read(buffer + 8);
      // A target size of the shader's own (Pharaoh's shroud decals: campaign_shroud_decal_params.inv_rt_size): by its
      // buffer's binding.
      for (uint32_t variable = 0; variable < variables && !target_sizes.empty(); ++variable) {
        const size_t entry = variable_at + variable_size * variable;
        const size_t buffer_name_at = data + read(buffer);
        if (buffer_name_at >= code.size()
            || !std::ranges::any_of(target_sizes, [&](const std::string& size) { return name_is(data + read(entry), size.c_str()); })) {
          continue;
        }
        const std::string_view rest(reinterpret_cast<const char*>(code.data() + buffer_name_at), code.size() - buffer_name_at);
        const std::string buffer_name(rest.substr(0, rest.find('\0')));
        for (uint32_t bound = 0; bound < bindings; ++bound) {
          const size_t binding = binding_at + 32 * size_t{bound};
          if (read(binding + 4) == 0 && name_is(data + read(binding), buffer_name.c_str())) {
            reflection.target_size_slot = read(binding + 20);
            reflection.target_size = read(entry + 4) / 16;
          }
        }
      }
      if (!name_is(data + read(buffer), "camera_VS_PS") && !name_is(data + read(buffer), "camera")) continue;
      for (uint32_t variable = 0; variable < variables; ++variable) {
        const size_t entry = variable_at + variable_size * variable;
        const size_t name = data + read(entry);
        const uint32_t start = read(entry + 4) / 16;
        if (name_is(name, "g_screen_size")) reflection.screen = start;
        if (name_is(name, "g_render_target_dimensions")) reflection.target = start;
        if (name_is(name, "g_viewport_dimensions")) reflection.viewport = start;
        if (name_is(name, "view_projection")) reflection.view_projection = start;
        if (name_is(name, "projection")) reflection.projection = start;
      }
    }
  }
  return reflection;
}

// VIEW_NDC: an NDC made from a texture's or the viewport's uv (Classify), the view's position as a camera projection's.
enum class Source { UNKNOWN, TEXTURE, VIEW, CAMERA_PROJECTION, VIEW_NDC };

// What a camera register is: the texture's size, the viewport's, the camera's (view-)projection.
inline Source CameraRegister(const Reflection& reflection, uint32_t reg) {
  if (reg == reflection.viewport) return Source::VIEW;
  if (reg == reflection.screen || reg == reflection.target) return Source::TEXTURE;
  if ((reflection.view_projection != UINT32_MAX && reg >= reflection.view_projection && reg < reflection.view_projection + 4)
      || (reflection.projection != UINT32_MAX && reg >= reflection.projection && reg < reflection.projection + 4)) {
    return Source::CAMERA_PROJECTION;
  }
  return Source::UNKNOWN;
}

// The component a source operand reads for its instruction's component `component`.
inline uint32_t SourceComponent(const Operand& operand, uint32_t component) {
  if (operand.mode == 1) return (operand.select >> (2 * component)) & 3;
  if (operand.mode == 2) return operand.select & 3;
  return component;
}

// A mad whose two written components take immediates (`a0`, `a1`) x and (`b0`, `b1`) +: its first two components
// (`more`: it may write others too).
inline bool MadWith(const Instruction& instruction, uint32_t a0, uint32_t a1, uint32_t b0, uint32_t b1,
                    std::array<uint32_t, 2>* components, bool more = false) {
  if (instruction.opcode != OP_MAD || instruction.operands.size() != 4) return false;
  const Operand& destination = instruction.operands[0];
  const Operand& scale = instruction.operands[2];
  const Operand& offset = instruction.operands[3];
  if (destination.type != TYPE_TEMP || destination.mode != 0 || destination.relative || scale.type != TYPE_IMMEDIATE
      || offset.type != TYPE_IMMEDIATE) {
    return false;
  }
  uint32_t found = 0;
  for (uint32_t component = 0; component < 4 && found < 2; ++component) {
    if ((destination.select & (1u << component)) != 0) (*components)[found++] = component;
  }
  if (found != 2 || (!more && (destination.select & ~((1u << (*components)[0]) | (1u << (*components)[1]))) != 0)) return false;
  return scale.values[(*components)[0]] == a0 && scale.values[(*components)[1]] == a1 && offset.values[(*components)[0]] == b0
         && offset.values[(*components)[1]] == b1;
}

// A uv to NDC (x 4: a half-size pass's uv of the full size): its two components.
inline bool UvToNdc(const Instruction& instruction, std::array<uint32_t, 2>* components) {
  return MadWith(instruction, TWO, MINUS_TWO, MINUS_ONE, ONE, components) || MadWith(instruction, FOUR, MINUS_FOUR, MINUS_ONE, ONE, components);
}

inline bool IsTextureRead(uint32_t opcode) {
  switch (opcode) {
    case OP_LD: case OP_SAMPLE: case OP_SAMPLE_C: case OP_SAMPLE_C_LZ: case OP_SAMPLE_L: case OP_SAMPLE_D: case OP_SAMPLE_B:
    case OP_GATHER4: case OP_GATHER4_C: case OP_GATHER4_PO: case OP_GATHER4_PO_C:
      return true;
    default:
      return false;
  }
}

// Where temp `reg`'s `components` (mask) were last made before instruction `index`: from the camera's texture size
// (TEXTURE), its viewport (VIEW), its (view-)projection or unknown. `viewport_chains`: a product (mul, mad, div) with any
// factor made from the viewport is VIEW (the game's own mapping to its viewport, which the render scale rewrites: uv x
// (c29.zw x c31.xy)), whatever its first factor is. An NDC made from a texture's or the viewport's uv is the view's
// position (Patch divides the texture's uv by the share first), as a projection's is: a uv projected back from it, and
// that uv's NDC again, are the view's (the contact march: its start the pixel's NDC, the loop's later positions that plus
// steps, followed back to the loop's entry). VIEW_NDC, never through an instruction reading another buffer's constants
// (a world position made from it projected by the overlay's or a shadow map's matrix is not the view's). `through_reads`
// false: what a texture read returns is UNKNOWN, not its coordinate's.
inline Source Classify(const std::vector<Instruction>& code, size_t index, uint32_t reg, uint32_t components,
                       const Reflection& reflection, int depth = 0, bool viewport_chains = false, bool through_reads = true) {
  if (depth > 8) return Source::UNKNOWN;
  for (size_t at = index; at-- > 0;) {
    const Instruction& instruction = code[at];
    if (instruction.operands.empty()) continue;
    const Operand& destination = instruction.operands[0];
    if (destination.type != TYPE_TEMP || destination.mode != 0 || destination.relative || destination.index[0] != reg
        || (destination.select & components) == 0) {
      continue;
    }
    if (!through_reads && IsTextureRead(instruction.opcode)) return Source::UNKNOWN;
    if (std::array<uint32_t, 2> ndc = {}; UvToNdc(instruction, &ndc)) {
      const Operand& uv = instruction.operands[1];
      if (uv.type == TYPE_TEMP && !uv.relative) {
        const uint32_t read = (1u << SourceComponent(uv, ndc[0])) | (1u << SourceComponent(uv, ndc[1]));
        const Source found = Classify(code, at, uv.index[0], read, reflection, depth + 1, viewport_chains, through_reads);
        if (found == Source::TEXTURE || found == Source::VIEW) return Source::VIEW_NDC;
      }
    }
    // The components of a temp source this instruction reads for those components.
    const auto read_of = [&](const Operand& operand) {
      uint32_t read = 0;
      for (uint32_t component = 0; component < 4; ++component) {
        if ((destination.select & components & (1u << component)) != 0) read |= 1u << SourceComponent(operand, component);
      }
      return read;
    };
    if (viewport_chains && (instruction.opcode == OP_MUL || instruction.opcode == OP_MAD || instruction.opcode == OP_DIV)) {
      const size_t factors = (instruction.opcode == OP_MAD) ? 3 : instruction.operands.size();
      for (size_t source = 1; source < factors; ++source) {
        const Operand& operand = instruction.operands[source];
        if (operand.relative) continue;
        const bool view = (operand.type == TYPE_CONSTANT_BUFFER && operand.index[0] == reflection.camera_slot
                           && CameraRegister(reflection, operand.index[1]) == Source::VIEW)
                          || (operand.type == TYPE_TEMP
                              && Classify(code, at, operand.index[0], read_of(operand), reflection, depth + 1, true, through_reads) == Source::VIEW);
        if (view) return Source::VIEW;
      }
    }
    // Its sources read for those components.
    for (size_t source = 1; source < instruction.operands.size(); ++source) {
      const Operand& operand = instruction.operands[source];
      if (operand.type == TYPE_CONSTANT_BUFFER && !operand.relative && operand.index[0] == reflection.camera_slot) {
        if (const Source found = CameraRegister(reflection, operand.index[1]); found != Source::UNKNOWN) return found;
      }
      if (operand.type == TYPE_CONSTANT_BUFFER && !operand.relative && operand.index[0] == reflection.target_size_slot
          && operand.index[1] == reflection.target_size) {
        return Source::TEXTURE;
      }
    }
    for (size_t source = 1; source < instruction.operands.size(); ++source) {
      const Operand& operand = instruction.operands[source];
      if (operand.type == TYPE_INPUT) return Source::UNKNOWN;
      if (operand.type != TYPE_TEMP || operand.relative) continue;
      const Source found = Classify(code, at, operand.index[0], read_of(operand), reflection, depth + 1, viewport_chains, through_reads);
      if (found == Source::VIEW_NDC
          && std::ranges::any_of(instruction.operands, [&](const Operand& constants) {
               return constants.type == TYPE_CONSTANT_BUFFER && constants.index[0] != reflection.camera_slot;
             })) {
        continue;
      }
      if (found != Source::UNKNOWN) return found;
    }
    return Source::UNKNOWN;
  }
  return Source::UNKNOWN;
}

// Whether temp `reg`'s `components` written at `index` are read as a texture read's coordinate before being written
// again.
// `through_copies`: also what a mov or movc hands on (the seas and lakes of Troy and Pharaoh choose between the bent and the still uv
// before their one read of the bed).
inline bool ReadAsCoordinate(const std::vector<Instruction>& code, size_t index, uint32_t reg, uint32_t components,
                             bool through_copies = false) {
  for (size_t at = index + 1; at < code.size(); ++at) {
    const Instruction& instruction = code[at];
    if (IsTextureRead(instruction.opcode) && instruction.operands.size() > 1 && instruction.operands[1].type == TYPE_TEMP
        && instruction.operands[1].index[0] == reg) {
      uint32_t read = 0;
      for (uint32_t component = 0; component < 2; ++component) read |= 1u << SourceComponent(instruction.operands[1], component);
      if ((read & components) != 0) return true;
    }
    if (!instruction.operands.empty()) {
      const Operand& destination = instruction.operands[0];
      if (through_copies && (instruction.opcode == OP_MOV || instruction.opcode == OP_MOVC) && destination.type == TYPE_TEMP
          && destination.mode == 0 && !destination.relative) {
        for (size_t source = (instruction.opcode == OP_MOVC ? 2 : 1); source < instruction.operands.size(); ++source) {
          const Operand& copied = instruction.operands[source];
          if (copied.type != TYPE_TEMP || copied.relative || copied.modified || copied.index[0] != reg) continue;
          uint32_t copies = 0;
          for (uint32_t component = 0; component < 4; ++component) {
            if ((destination.select & (1u << component)) != 0 && (components & (1u << SourceComponent(copied, component))) != 0) copies |= 1u << component;
          }
          if (std::popcount(copies) == 2 && ReadAsCoordinate(code, at, destination.index[0], copies, true)) return true;
        }
      }
      if (destination.type == TYPE_TEMP && destination.mode == 0 && destination.index[0] == reg
          && (destination.select & components) == components) {
        return false;
      }
    }
  }
  return false;
}

// The patched code (empty: nothing to patch) and what was patched, for the log.
struct Patched {
  std::vector<uint8_t> code;
  uint32_t ndc = 0;
  uint32_t projected = 0;
  uint32_t region = 0;
  uint32_t whole = 0;
  uint32_t offset = 0;
};

// `region_slots`: the texture slots (bit per slot) whose reads take the frame's render share (render-space textures
// read by a pass at the display's size: after DLSS, or a full-size pass); the reads of `reflection.whole_slots` take
// the draw's share out. `viewport_chains` (Install's): a uv or a projected uv the game itself scales by its viewport
// (c29, which the render scale rewrites) is the view's already, not patched.
inline Patched Patch(std::span<const uint8_t> code, const Reflection& reflection, uint64_t region_slots = 0, bool viewport_chains = false) {
  Patched result;
  if (reflection.slot_taken) return result;
  const bool camera = (reflection.camera_slot != UINT32_MAX && reflection.screen != UINT32_MAX) || reflection.target_size_slot != UINT32_MAX;
  if (!camera && region_slots == 0 && reflection.whole_slots == 0) return result;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return result;
  // A compute shader has no rasterizer: its screen positions are all texture coordinates.
  const bool compute = (tokens[0] >> 16) == 5;

  std::vector<Instruction> instructions;
  size_t temps_at = 0;
  size_t code_at = 0;
  uint64_t two_dimensional = 0;  // texture2d slots (dcl_resource)
  for (size_t at = 2; at < tokens.size();) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return result;
    if (IsDeclaration(opcode, tokens[at])) {
      if (opcode == OP_DCL_TEMPS) temps_at = at;
      // dcl_resource_texture2d: dimension 3, its slot the operand's index.
      if (opcode == OP_DCL_RESOURCE && ((tokens[at] >> 11) & 0x1F) == 3 && length >= 4 && tokens[at + 2] < 64) {
        two_dimensional |= uint64_t{1} << tokens[at + 2];
      }
      code_at = at + length;
      at += length;
      continue;
    }
    Instruction instruction = {.at = at, .length = length, .opcode = opcode};
    if (opcode != OP_CUSTOMDATA) {
      size_t next = at + 1;
      if ((tokens[at] >> 31) != 0) {
        while (next < at + length && (tokens[next] >> 31) != 0) ++next;
        ++next;
      }
      while (next < at + length) {
        Operand operand;
        const size_t operand_length = ParseOperand(tokens, next, at + length, &operand);
        if (operand_length == 0) return result;  // an unknown form: left as it is
        instruction.operands.push_back(operand);
        next += operand_length;
      }
    }
    instructions.push_back(std::move(instruction));
    at += length;
  }
  if (temps_at == 0) return result;

  enum class Kind { NDC, PROJECTED, REGION, SPLIT, WHOLE, OFFSET, FOOTPRINT };
  struct Site {
    size_t instruction = 0;
    Kind kind = Kind::NDC;
    std::array<uint32_t, 2> components = {};
    size_t operand = 0;  // OFFSET: the mad's operand that is x the share
  };
  std::vector<Site> sites;
  // The projected uvs Patch leaves in the view's units (a texel address's uv, one the game maps to its viewport itself).
  std::vector<size_t> view_unit_projections;
  // The temp components an operand of `reader` reads for the components `reader` writes.
  const auto read_for_written = [](const Instruction& reader, const Operand& operand) {
    uint32_t components_read = 0;
    for (uint32_t component = 0; component < 4; ++component) {
      if ((reader.operands[0].select & (1u << component)) != 0) components_read |= 1u << SourceComponent(operand, component);
    }
    return components_read;
  };
  // Whether temp `factor`'s `needed` components before instruction `before` are a texture's size (resinfo, through mov,
  // utof, itof and max: both of its operands).
  const auto texture_size = [&](const auto& self, const Operand& factor, size_t before, uint32_t needed, int depth) -> bool {
    if (depth > 4 || factor.type != TYPE_TEMP || factor.relative) return false;
    for (size_t at = before; at-- > 0;) {
      const Instruction& writer = instructions[at];
      const auto& operands = writer.operands;
      if (operands.empty() || operands[0].type != TYPE_TEMP || operands[0].mode != 0 || operands[0].relative
          || operands[0].index[0] != factor.index[0] || (operands[0].select & needed) == 0) {
        continue;
      }
      if (writer.opcode == OP_RESINFO) return true;
      const bool moved = (writer.opcode == OP_MOV || writer.opcode == OP_UTOF || writer.opcode == OP_ITOF) && operands.size() == 2;
      if (!moved && (writer.opcode != OP_MAX || operands.size() != 3)) return false;
      for (size_t source = 1; source < operands.size(); ++source) {
        uint32_t next = 0;
        for (uint32_t component = 0; component < 4; ++component) {
          if ((needed & (1u << component)) != 0) next |= 1u << SourceComponent(operands[source], component);
        }
        if (!self(self, operands[source], at, next, depth + 1)) return false;
      }
      return true;
    }
    return false;
  };
  for (size_t index = 0; index < instructions.size(); ++index) {
    const Instruction& instruction = instructions[index];
    std::array<uint32_t, 2> components = {};
    if (camera && UvToNdc(instruction, &components)) {
      const Operand& source = instruction.operands[1];
      if (source.type != TYPE_TEMP || source.relative || source.mode != 1) continue;
      const uint32_t read = (1u << SourceComponent(source, components[0])) | (1u << SourceComponent(source, components[1]));
      // An NDC made again from one of those uvs (its writer, through movs) is the view's NDC already: not divided (the
      // contact march's "NDC again" from its texel addresses' uv).
      bool view_units = false;
      size_t before = index;
      uint32_t reg = source.index[0];
      uint32_t mask = read;
      for (int step = 0; step < 4; ++step) {
        size_t writer_at = before;
        for (size_t at = before; at-- > 0;) {
          const auto& operands = instructions[at].operands;
          if (!operands.empty() && operands[0].type == TYPE_TEMP && operands[0].mode == 0 && !operands[0].relative
              && operands[0].index[0] == reg && (operands[0].select & mask) != 0) {
            writer_at = at;
            break;
          }
        }
        if (writer_at == before) break;
        view_units = std::ranges::find(view_unit_projections, writer_at) != view_unit_projections.end();
        const Instruction& writer = instructions[writer_at];
        if (view_units || writer.opcode != OP_MOV || writer.operands.size() != 2) break;
        const Operand& moved = writer.operands[1];
        if (moved.type != TYPE_TEMP || moved.relative || moved.modified) break;
        uint32_t moved_mask = 0;
        for (uint32_t component = 0; component < 4; ++component) {
          if ((mask & (1u << component)) != 0) moved_mask |= 1u << SourceComponent(moved, component);
        }
        reg = moved.index[0];
        mask = moved_mask;
        before = writer_at;
      }
      if (view_units) continue;
      if (const Source found = Classify(instructions, index, source.index[0], read, reflection, 0, viewport_chains);
          found == Source::TEXTURE || found == Source::VIEW_NDC) {
        sites.push_back({.instruction = index, .kind = Kind::NDC, .components = components});
      }
    } else if (camera && MadWith(instruction, HALF, MINUS_HALF, HALF, HALF, &components, true)) {
      const Operand& destination = instruction.operands[0];
      const Operand& source = instruction.operands[1];
      // A screen position (the camera's projection) read as a coordinate; not another projection (the campaign's
      // overlay, decals' own).
      if (source.type != TYPE_TEMP || source.relative) continue;
      const uint32_t read = (1u << SourceComponent(source, components[0])) | (1u << SourceComponent(source, components[1]));
      const uint32_t written = (1u << components[0]) | (1u << components[1]);
      if (const Source found = Classify(instructions, index, source.index[0], read, reflection);
          found != Source::CAMERA_PROJECTION && found != Source::VIEW_NDC) {
        continue;
      }
      // Viewport chains: a projected uv first read by a product (mul, mad) whose other factor is made from the viewport (the
      // game's own mapping to it: Pharaoh's battlefog sun_scan, (c29.xy x c31.zw) x the projected uv) is the view's already.
      bool scaled_by_viewport = false;
      for (size_t at = index + 1; viewport_chains && at < instructions.size(); ++at) {
        const Instruction& reader = instructions[at];
        if (reader.operands.empty()) continue;
        const bool product = reader.opcode == OP_MUL || reader.opcode == OP_MAD;
        // The temp components an operand reads: a product's for the components it writes, any other's all it selects.
        const auto read_of = [&](const Operand& operand) {
          uint32_t components_read = 0;
          for (uint32_t component = 0; component < 4; ++component) {
            if (!product || (reader.operands[0].select & (1u << component)) != 0) components_read |= 1u << SourceComponent(operand, component);
          }
          return components_read;
        };
        const auto ours = [&](const Operand& operand) {
          return operand.type == TYPE_TEMP && !operand.relative && operand.index[0] == destination.index[0] && (read_of(operand) & written) != 0;
        };
        bool reads = false;
        for (size_t operand_at = 1; operand_at < reader.operands.size() && !reads; ++operand_at) reads = ours(reader.operands[operand_at]);
        if (reads) {
          // The factors (mul's two, mad's first two).
          for (size_t factor = 1; product && factor < 3 && !scaled_by_viewport; ++factor) {
            const Operand& operand = reader.operands[factor];
            if (ours(operand) || operand.relative) continue;
            scaled_by_viewport = (operand.type == TYPE_CONSTANT_BUFFER && operand.index[0] == reflection.camera_slot
                                  && CameraRegister(reflection, operand.index[1]) == Source::VIEW)
                                 || (operand.type == TYPE_TEMP
                                     && Classify(instructions, at, operand.index[0], read_of(operand), reflection, 0, true) == Source::VIEW);
          }
          break;
        }
        const Operand& overwritten = reader.operands[0];
        if (overwritten.type == TYPE_TEMP && overwritten.mode == 0 && overwritten.index[0] == destination.index[0]
            && (overwritten.select & written) == written) {
          break;
        }
      }
      if (scaled_by_viewport) {
        view_unit_projections.push_back(index);
        continue;
      }
      if (!compute && !ReadAsCoordinate(instructions, index, destination.index[0], written)) {
        view_unit_projections.push_back(index);
        // Each texel address made from it until it is written again (the contact march's: uv x utof(resinfo), then
        // rounded, ftoi and clamped for its ld; the depth's, then the hit's G-buffer flag's): that product x the draw's
        // share, the uv left as it is (the march takes its NDC from it again).
        const auto size_factor = [&](const Instruction& reader, size_t reader_at, const Operand& factor) {
          return texture_size(texture_size, factor, reader_at, read_for_written(reader, factor), 0);
        };
        for (size_t at = index + 1; at < instructions.size(); ++at) {
          const Instruction& reader = instructions[at];
          if (reader.operands.empty()) continue;
          const auto ours = [&](const Operand& operand) {
            return operand.type == TYPE_TEMP && !operand.relative && operand.index[0] == destination.index[0]
                   && (read_for_written(reader, operand) & written) != 0;
          };
          if (reader.opcode == OP_MUL && reader.operands.size() == 3 && reader.operands[0].type == TYPE_TEMP
              && reader.operands[0].mode == 0 && std::popcount(reader.operands[0].select) == 2
              && ((ours(reader.operands[1]) && size_factor(reader, at, reader.operands[2]))
                  || (ours(reader.operands[2]) && size_factor(reader, at, reader.operands[1])))) {
            const uint32_t low = std::countr_zero(reader.operands[0].select);
            const uint32_t high = 31 - std::countl_zero(reader.operands[0].select);
            sites.push_back({.instruction = at, .kind = Kind::PROJECTED, .components = {low, high}});
          }
          const Operand& overwritten = reader.operands[0];
          if (overwritten.type == TYPE_TEMP && overwritten.mode == 0 && overwritten.index[0] == destination.index[0]
              && (overwritten.select & written) != 0) {
            break;
          }
        }
        continue;
      }
      sites.push_back({.instruction = index, .kind = Kind::PROJECTED, .components = components});
    } else if (camera && instruction.opcode == OP_MAD && instruction.operands.size() == 4) {
      // A texture's uv plus a distortion d made from a texture read (the water's refraction and mirror, from its normal map;
      // heat haze; in the view's uv units), read as a coordinate: d x the draw's share, as the uv is. Without it the
      // distortion grew by 1 / share below 100% (and a whole texture's read divides it by the share again). Two forms:
      // pixel x g_screen_size.zw + d (seas), and d x k + the uv (rivers, planes: the uv was read once before). Offsets of
      // constants alone (a blur's taps, a texel apart) stay.
      const Operand& destination = instruction.operands[0];
      const Operand& factor = instruction.operands[2];
      const Operand& added = instruction.operands[3];
      if (destination.type != TYPE_TEMP || destination.mode != 0 || destination.relative || std::popcount(destination.select) != 2
          || factor.relative || added.type != TYPE_TEMP || added.relative) {
        continue;
      }
      components = {static_cast<uint32_t>(std::countr_zero(destination.select)), static_cast<uint32_t>(31 - std::countl_zero(destination.select))};
      // A place on the texture by the instructions alone: what a texture read returns is none, wherever it was read.
      const auto is_place = [&](const Operand& operand) {
        return Classify(instructions, index, operand.index[0], read_for_written(instruction, operand), reflection, 0, false, false) == Source::TEXTURE;
      };
      // Its texture size's reciprocal (zw) for both components.
      const bool by_size = factor.type == TYPE_CONSTANT_BUFFER && factor.index[0] == reflection.camera_slot
                           && CameraRegister(reflection, factor.index[1]) == Source::TEXTURE && SourceComponent(factor, components[0]) == 2
                           && SourceComponent(factor, components[1]) == 3;
      const size_t offset_operand = by_size ? 3 : 1;
      const Operand& offset = instruction.operands[offset_operand];
      if (offset.type != TYPE_TEMP || offset.relative || offset.mode != 1
          || (!by_size && (compute || added.modified || (factor.type == TYPE_TEMP && is_place(factor)) || !is_place(added)))
          || !ReadAsCoordinate(instructions, index, destination.index[0], destination.select, true) || is_place(offset)) {
        continue;
      }
      // Whether the offset was made from a texture read, however far back (a wave's normal: over a dozen instructions).
      struct Value {
        size_t before = 0;
        uint32_t reg = 0;
        uint32_t mask = 0;
      };
      std::vector<Value> values = {{.before = index, .reg = offset.index[0], .mask = read_for_written(instruction, offset)}};
      std::vector<uint32_t> followed(instructions.size());
      bool made_from_read = false;
      while (!values.empty() && !made_from_read) {
        const Value value = values.back();
        values.pop_back();
        for (size_t at = value.before; at-- > 0;) {
          const Instruction& writer = instructions[at];
          if (writer.operands.empty()) continue;
          const Operand& written = writer.operands[0];
          if (written.type != TYPE_TEMP || written.mode != 0 || written.relative || written.index[0] != value.reg
              || (written.select & value.mask) == 0) {
            continue;
          }
          made_from_read = IsTextureRead(writer.opcode);
          const uint32_t made = written.select & value.mask & ~followed[at];
          followed[at] |= made;
          for (size_t source = 1; source < writer.operands.size() && made != 0; ++source) {
            const Operand& operand = writer.operands[source];
            if (operand.type != TYPE_TEMP || operand.relative) continue;
            uint32_t read = 0;
            for (uint32_t component = 0; component < 4; ++component) {
              if ((made & (1u << component)) != 0) read |= 1u << SourceComponent(operand, component);
            }
            values.push_back({.before = at, .reg = operand.index[0], .mask = read});
          }
          break;
        }
      }
      if (made_from_read) sites.push_back({.instruction = index, .kind = Kind::OFFSET, .components = components, .operand = offset_operand});
    } else if (camera && instruction.opcode == OP_DIV && instruction.operands.size() == 3) {
      // A footprint in the view's NDC: a constant over a texture's size, taken through the camera's matrices before it is
      // written again, not read as a coordinate (Pharaoh's sun march: 6 / max(width, height) through the inverse
      // projection, the size of its dither cells). Over the draw's share, as an NDC is: the same view pixels as at 100%
      // (the texture's size alone gave cells 1 / share times finer).
      const Operand& destination = instruction.operands[0];
      if (destination.type != TYPE_TEMP || destination.mode != 0 || destination.relative || std::popcount(destination.select) != 2
          || instruction.operands[1].type != TYPE_IMMEDIATE
          || !texture_size(texture_size, instruction.operands[2], index, read_for_written(instruction, instruction.operands[2]), 0)
          || ReadAsCoordinate(instructions, index, destination.index[0], destination.select)) {
        continue;
      }
      bool through_camera = false;
      for (size_t at = index + 1; at < instructions.size() && !through_camera; ++at) {
        const auto& operands = instructions[at].operands;
        if (operands.empty()) continue;
        bool reads = false, matrix = false;
        for (size_t source = 1; source < operands.size(); ++source) {
          const Operand& operand = operands[source];
          if (operand.relative) continue;
          if (operand.type == TYPE_TEMP && operand.index[0] == destination.index[0]) {
            for (uint32_t component = 0; component < 4; ++component) {
              reads |= (destination.select & (1u << SourceComponent(operand, component))) != 0;
            }
          }
          if (operand.type == TYPE_CONSTANT_BUFFER && operand.index[0] == reflection.camera_slot) {
            const Source source_kind = CameraRegister(reflection, operand.index[1]);
            matrix |= source_kind != Source::TEXTURE && source_kind != Source::VIEW;
          }
        }
        through_camera = reads && matrix;
        if (operands[0].type == TYPE_TEMP && operands[0].mode == 0 && operands[0].index[0] == destination.index[0]
            && (operands[0].select & destination.select) != 0) {
          break;
        }
      }
      if (through_camera) {
        sites.push_back({.instruction = index, .kind = Kind::FOOTPRINT,
                         .components = {static_cast<uint32_t>(std::countr_zero(destination.select)),
                                        static_cast<uint32_t>(31 - std::countl_zero(destination.select))}});
      }
    } else {
      switch (instruction.opcode) {
        case OP_LD: case OP_SAMPLE: case OP_SAMPLE_C: case OP_SAMPLE_C_LZ: case OP_SAMPLE_L: case OP_SAMPLE_D:
        case OP_SAMPLE_B: case OP_GATHER4: case OP_GATHER4_C: {
          if (instruction.operands.size() < 3) break;
          const Operand& address = instruction.operands[1];
          const Operand& resource = instruction.operands[2];
          if (resource.type != 7 || resource.index[0] >= 64 || address.relative || address.modified) break;
          const uint64_t slot = uint64_t{1} << resource.index[0];
          if ((region_slots & slot) != 0 && (two_dimensional & slot) != 0) {
            sites.push_back({.instruction = index, .kind = Kind::REGION});
            break;
          }
          // A projected uv made in two instructions: u by mul rD.c, rA.a, l(0.5) and v by mad rD.c, -rB.b, l(0.5),
          // l(1.0) (or rB.b, l(-0.5)), rA.a and rB.b the camera's projection (NDC + 1).
          bool split = camera && instruction.opcode != OP_LD && address.type == TYPE_TEMP && address.mode == 1;
          for (uint32_t coordinate = 0; coordinate < 2 && split; ++coordinate) {
            const uint32_t component = SourceComponent(address, coordinate);
            size_t writer_at = index;
            for (size_t at = index; at-- > 0;) {
              const auto& operands = instructions[at].operands;
              if (!operands.empty() && operands[0].type == TYPE_TEMP && operands[0].mode == 0 && !operands[0].relative
                  && operands[0].index[0] == address.index[0] && (operands[0].select & (1u << component)) != 0) {
                writer_at = at;
                break;
              }
            }
            const Instruction& writer = instructions[writer_at];
            const auto& operands = writer.operands;
            const bool u = coordinate == 0 && writer.opcode == OP_MUL && operands.size() == 3 && !operands[1].modified
                           && operands[2].type == TYPE_IMMEDIATE && operands[2].values[component] == HALF;
            const bool v = coordinate == 1 && writer.opcode == OP_MAD && operands.size() == 4 && operands[2].type == TYPE_IMMEDIATE
                           && operands[3].type == TYPE_IMMEDIATE && operands[3].values[component] == ONE
                           && ((operands[1].negated && operands[2].values[component] == HALF)
                               || (!operands[1].modified && operands[2].values[component] == MINUS_HALF));
            split = writer_at != index && (u || v) && operands[1].type == TYPE_TEMP && !operands[1].relative
                    && Classify(instructions, writer_at, operands[1].index[0], 1u << SourceComponent(operands[1], component), reflection)
                           == Source::CAMERA_PROJECTION;
          }
          // A whole texture's read: its coordinate over the draw's share (a split projection's is the view's already).
          if (split) {
            if ((reflection.whole_slots & slot) == 0) sites.push_back({.instruction = index, .kind = Kind::SPLIT});
          } else if ((reflection.whole_slots & slot) != 0 && (two_dimensional & slot) != 0) {
            sites.push_back({.instruction = index, .kind = Kind::WHOLE});
          }
          break;
        }
        default:
          break;
      }
    }
  }
  if (sites.empty()) return result;
  // In code order (a texel address's site is the product after its uv, found at the uv), each instruction once: patched
  // from the last back below.
  std::ranges::sort(sites, {}, &Site::instruction);
  sites.erase(std::ranges::unique(sites, {}, &Site::instruction).begin(), sites.end());

  // Two more temps: rS the share (cb12, 0 -> 1: xy the draw's, zw the frame's) and rU a site's coordinate.
  const uint32_t share = tokens[temps_at + 1];
  const uint32_t uv = share + 1;
  const auto masked = [](uint32_t index, uint32_t mask) {
    return std::vector<uint32_t>{2u | (mask << 4) | (TYPE_TEMP << 12) | (1u << 20), index};
  };
  const auto swizzled = [](uint32_t index, uint32_t swizzle) {
    return std::vector<uint32_t>{2u | (1u << 2) | (swizzle << 4) | (TYPE_TEMP << 12) | (1u << 20), index};
  };
  const auto constant = [](uint32_t swizzle) {
    return std::vector<uint32_t>{2u | (1u << 2) | (swizzle << 4) | (TYPE_CONSTANT_BUFFER << 12) | (2u << 20), SLOT, 0};
  };
  const auto immediate = [](uint32_t value) {
    return std::vector<uint32_t>{2u | (TYPE_IMMEDIATE << 12), value, value, value, value};
  };
  const auto instruction = [](std::vector<uint32_t>* added, uint32_t opcode, std::initializer_list<std::vector<uint32_t>> operands) {
    size_t length = 1;
    for (const auto& operand : operands) length += operand.size();
    added->push_back(opcode | (static_cast<uint32_t>(length) << 24));
    for (const auto& operand : operands) added->insert(added->end(), operand.begin(), operand.end());
  };
  // A swizzle that puts x at the first component and y at the second (each other component x).
  const auto to_components = [](const std::array<uint32_t, 2>& components) { return (1u << (2 * components[1])); };
  // An instruction with one operand replaced (its length updated).
  const auto replaced = [&](const Instruction& original, const Operand& operand, const std::vector<uint32_t>& with) {
    std::vector<uint32_t> rewritten(tokens.begin() + static_cast<ptrdiff_t>(original.at),
                                    tokens.begin() + static_cast<ptrdiff_t>(operand.at));
    rewritten.insert(rewritten.end(), with.begin(), with.end());
    rewritten.insert(rewritten.end(), tokens.begin() + static_cast<ptrdiff_t>(operand.at + operand.length),
                     tokens.begin() + static_cast<ptrdiff_t>(original.at + original.length));
    rewritten[0] = (rewritten[0] & ~(0x7Fu << 24)) | (static_cast<uint32_t>(rewritten.size()) << 24);
    return rewritten;
  };
  const auto put = [&](const Instruction& original, const std::vector<uint32_t>& code_tokens) {
    tokens.erase(tokens.begin() + static_cast<ptrdiff_t>(original.at), tokens.begin() + static_cast<ptrdiff_t>(original.at + original.length));
    tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(original.at), code_tokens.begin(), code_tokens.end());
  };
  std::vector<uint32_t> share_code;
  instruction(&share_code, OP_EQ, {masked(uv, 0b1111), constant(0xE4), immediate(0)});
  instruction(&share_code, OP_MOVC, {masked(share, 0b1111), swizzled(uv, 0xE4), immediate(ONE), constant(0xE4)});

  // From the last site back (the earlier ones keep their place).
  for (auto site = sites.rbegin(); site != sites.rend(); ++site) {
    const Instruction& original = instructions[site->instruction];
    if (site->kind == Kind::NDC || site->kind == Kind::OFFSET) {
      // div rU.xy, <the mad's uv, its two components into x / y>, rS.xyxx (an offset: mul rU.xy, <the mad's offset>,
      // rS.xyxx); the mad then reads rU.
      const bool ndc = site->kind == Kind::NDC;
      const Operand& source = original.operands[ndc ? 1 : site->operand];
      std::vector<uint32_t> uv_operand(tokens.begin() + static_cast<ptrdiff_t>(source.at),
                                       tokens.begin() + static_cast<ptrdiff_t>(source.at + source.length));
      const uint32_t x = SourceComponent(source, site->components[0]);
      const uint32_t y = SourceComponent(source, site->components[1]);
      uv_operand[0] = (uv_operand[0] & ~0xFF0u) | ((x | (y << 2) | (x << 4) | (x << 6)) << 4);
      std::vector<uint32_t> added;
      instruction(&added, (ndc ? OP_DIV : OP_MUL), {masked(uv, 0b0011), uv_operand, swizzled(share, 0x04)});
      const auto rewritten = replaced(original, source, swizzled(uv, to_components(site->components)));
      added.insert(added.end(), rewritten.begin(), rewritten.end());
      put(original, added);
      if (ndc) {
        ++result.ndc;
      } else {
        ++result.offset;
      }
    } else if (site->kind == Kind::PROJECTED || site->kind == Kind::FOOTPRINT) {
      // mul rD.c0c1, rD.c0c1, rS.(x at c0, y at c1) right after the mad (a footprint: div, counted as an NDC).
      const bool projected = site->kind == Kind::PROJECTED;
      const uint32_t destination = original.operands[0].index[0];
      const uint32_t mask = (1u << site->components[0]) | (1u << site->components[1]);
      std::vector<uint32_t> scale;
      instruction(&scale, (projected ? OP_MUL : OP_DIV),
                  {masked(destination, mask), swizzled(destination, 0xE4), swizzled(share, to_components(site->components))});
      tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(original.at + original.length), scale.begin(), scale.end());
      if (projected) {
        ++result.projected;
      } else {
        ++result.ndc;
      }
    } else {
      // mov rU, <its coordinate>; its xy x the frame's share (a split projection: the draw's; a whole texture: over the
      // draw's; ld: texel indices, through float); the read takes rU.
      const Operand& address = original.operands[1];
      std::vector<uint32_t> address_tokens(tokens.begin() + static_cast<ptrdiff_t>(address.at),
                                           tokens.begin() + static_cast<ptrdiff_t>(address.at + address.length));
      const auto coordinate_share = swizzled(share, (site->kind == Kind::REGION ? 0x0E : 0x04));
      const uint32_t scale = (site->kind == Kind::WHOLE ? OP_DIV : OP_MUL);
      std::vector<uint32_t> added;
      instruction(&added, OP_MOV, {masked(uv, 0b1111), address_tokens});
      if (original.opcode == OP_LD) {
        instruction(&added, OP_UTOF, {masked(uv, 0b0011), swizzled(uv, 0x04)});
        instruction(&added, scale, {masked(uv, 0b0011), swizzled(uv, 0x04), coordinate_share});
        instruction(&added, OP_FTOU, {masked(uv, 0b0011), swizzled(uv, 0x04)});
      } else {
        instruction(&added, scale, {masked(uv, 0b0011), swizzled(uv, 0x04), coordinate_share});
      }
      const auto rewritten = replaced(original, address, swizzled(uv, 0xE4));
      added.insert(added.end(), rewritten.begin(), rewritten.end());
      put(original, added);
      if (site->kind == Kind::SPLIT) {
        ++result.projected;
      } else if (site->kind == Kind::WHOLE) {
        ++result.whole;
      } else {
        ++result.region;
      }
    }
  }
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(code_at), share_code.begin(), share_code.end());
  // cb12[1] declared before dcl_temps; two more temps.
  const std::array<uint32_t, 4> declaration = dxbc::ConstantBufferDeclaration(SLOT, 1);
  tokens[temps_at + 1] += 2;
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(temps_at), declaration.begin(), declaration.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  result.code = dxbc::Write(code, program);
  return result;
}

// A shader's region read slots and whether it draws its whole target while scaled (RegionRead).
struct Reads {
  uint64_t region_slots = 0;
  bool whole = false;
  uint32_t size_slot = UINT32_MAX;  // RegionRead's
};

struct Runtime {
  std::shared_mutex mutex;
  // The patched bytecode by the game's hash (kept: the game may create the shader again), and the code pointers the
  // pipelines get (patched or the addon's render_scale shaders) and their pipelines, each with its reads.
  std::unordered_map<uint32_t, std::vector<uint8_t>> patched;
  std::unordered_map<const void*, Reads> wanted_code;
  // Another patch's code, on top of this module's or before it (Repatched), by the game's hash it stands for (OriginalHash).
  std::unordered_map<const void*, uint32_t> repatched;
  std::unordered_map<uint64_t, Reads> pipelines;
  // The addon's region reads by the game's shader hash, and the whole textures' names (Install).
  std::unordered_map<uint32_t, Reads> region_reads;
  std::vector<std::string> whole_textures;
  std::vector<std::string> target_sizes;  // SetTargetSizes'
  bool viewport_chains = false;  // SetViewportChains'
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Buffer> constants;
  std::array<float, 4> uploaded = {};
  bool bound = false;  // this frame's draws bound cb12
};
static Runtime runtime;
// Render / display of this frame (0: not scaled), and the display's size.
static std::atomic<float> frame_share_x = 0.f;
static std::atomic<float> frame_share_y = 0.f;
static std::atomic<uint32_t> display_width = 0;
static std::atomic<uint32_t> display_height = 0;

inline bool OnCreatePipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                             const reshade::api::pipeline_subobject* subobjects) {
  if (device->get_api() != reshade::api::device_api::d3d11) return false;
  bool modified = false;
  for (uint32_t index = 0; index < subobject_count; ++index) {
    const auto type = subobjects[index].type;
    if (type != reshade::api::pipeline_subobject_type::pixel_shader && type != reshade::api::pipeline_subobject_type::compute_shader) {
      continue;
    }
    auto* desc = static_cast<reshade::api::shader_desc*>(subobjects[index].data);
    if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    const std::span<const uint8_t> code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    const std::unique_lock lock(runtime.mutex);
    // Another patch may have come first (the shadows' in every game but Attila, Thrones' water): the game's hash, not the
    // patched bytes'.
    const auto known = runtime.repatched.find(desc->code);
    const uint32_t hash = (known != runtime.repatched.end() ? known->second : renodx::utils::hash::ComputeCRC32(code.data(), code.size()));
    auto found = runtime.patched.find(hash);
    if (found == runtime.patched.end()) {
      const dxbc::Program program = dxbc::Read(code);
      const Reflection reflection = Reflect(code, program, runtime.whole_textures, runtime.target_sizes);
      if (reflection.render_scale) {
        runtime.wanted_code.emplace(desc->code, Reads{});
        continue;
      }
      const auto region = runtime.region_reads.find(hash);
      Patched patched = Patch(code, reflection, region != runtime.region_reads.end() ? region->second.region_slots : 0,
                              runtime.viewport_chains);
      if (patched.region == 0) {
        runtime.region_reads.erase(hash);
      }
      if (!patched.code.empty()) {
        renodx::utils::log::i("[Total War] Render scale: ", (type == reshade::api::pipeline_subobject_type::compute_shader ? "compute" : "pixel"),
                              " shader ", std::format("0x{:08X}", hash), " patched (", patched.ndc, " positions, ", patched.projected,
                              " projected reads, ", patched.region, " region reads, ", patched.whole, " whole reads, ", patched.offset, " offsets).");
      }
      found = runtime.patched.emplace(hash, std::move(patched.code)).first;
    }
    if (found->second.empty()) continue;
    desc->code = found->second.data();
    desc->code_size = found->second.size();
    const auto region = runtime.region_reads.find(hash);
    runtime.wanted_code.emplace(desc->code, region != runtime.region_reads.end() ? region->second : Reads{});
    modified = true;
  }
  return modified;
}

inline void OnInitPipeline(renodx::utils::pipeline::PipelineInfo* info, uint32_t subobject_count,
                           const reshade::api::pipeline_subobject* subobjects) {
  for (uint32_t index = 0; index < subobject_count; ++index) {
    const auto type = subobjects[index].type;
    if (type != reshade::api::pipeline_subobject_type::pixel_shader && type != reshade::api::pipeline_subobject_type::compute_shader) {
      continue;
    }
    const auto* desc = static_cast<const reshade::api::shader_desc*>(subobjects[index].data);
    if (desc == nullptr) continue;
    std::unique_lock lock(runtime.mutex);
    if (const auto wanted = runtime.wanted_code.find(desc->code); wanted != runtime.wanted_code.end()) {
      runtime.pipelines[info->pipeline.handle] = wanted->second;
      lock.unlock();
      // OnCommand's gate answers from runtime.pipelines; command_action's init callback already ran.
      renodx::utils::command_action::fast::Invalidate();
    }
  }
}

inline void OnDestroyPipeline(const renodx::utils::pipeline::PipelineInfo& info) {
  std::unique_lock lock(runtime.mutex);
  if (runtime.pipelines.erase(info.pipeline.handle) == 0u) return;
  lock.unlock();
  renodx::utils::command_action::fast::Invalidate();
}

// cb12 for a patched (or render_scale) shader's draw / dispatch: `values` (xy the draw's share, zw the frame's), for
// the compute, pixel or (the addon's render_scale vertex shaders) vertex stage. No call on the context under the lock:
// Direct3D destroys what the game let go of inside one, on this thread, and those destroy events take the lock
// (OnDestroyPipeline).
inline void Bind(ID3D11DeviceContext* native, const std::array<float, 4>& values, reshade::api::pipeline_stage stage) {
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  ComPtr<ID3D11Buffer> constants;
  bool uploaded = false;
  {
    const std::shared_lock lock(runtime.mutex);
    if (runtime.device == device) {
      constants = runtime.constants;
      uploaded = (constants && values == runtime.uploaded);
    }
  }
  if (!constants) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device->CreateBuffer(&desc, nullptr, constants.GetAddressOf()))) return;
  }
  if (!uploaded) {
    native->UpdateSubresource(constants.Get(), 0, nullptr, values.data(), 0, 0);
  }
  if (stage == reshade::api::pipeline_stage::compute_shader) {
    native->CSSetConstantBuffers(SLOT, 1, constants.GetAddressOf());
  } else if (stage == reshade::api::pipeline_stage::vertex_shader) {
    native->VSSetConstantBuffers(SLOT, 1, constants.GetAddressOf());
  } else {
    native->PSSetConstantBuffers(SLOT, 1, constants.GetAddressOf());
  }
  const std::unique_lock lock(runtime.mutex);
  runtime.device.Swap(device);  // another device's go after the lock
  runtime.constants.Swap(constants);
  runtime.uploaded = values;
  runtime.bound = true;
}

// The bound shader's reads if it is patched (or a render_scale shader).
inline std::optional<Reads> Patched(reshade::api::command_list* cmd_list, reshade::api::pipeline_stage stage,
                                    renodx::utils::state::CommandListStateCache* cache) {
  const auto pipeline = renodx::utils::state::GetBoundShaderPipeline(cmd_list, stage, cache);
  if (pipeline.handle == 0u) return std::nullopt;
  const std::shared_lock lock(runtime.mutex);
  const auto found = runtime.pipelines.find(pipeline.handle);
  if (found == runtime.pipelines.end()) return std::nullopt;
  return found->second;
}

// Whether the 3D draws `view`'s texture at render scale: the display's size (or a halving of it).
inline bool DisplaySized(ID3D11ShaderResourceView* view) {
  ComPtr<ID3D11Resource> resource;
  if (view != nullptr) view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (!resource || FAILED(resource.As(&texture))) return false;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const uint32_t width = display_width.load(std::memory_order_relaxed);
  const uint32_t height = display_height.load(std::memory_order_relaxed);
  for (uint32_t halving = 0; halving < 4; ++halving) {
    if (desc.Width == (width >> halving) && desc.Height == (height >> halving)) return true;
  }
  return false;
}

// The render scale's viewport and scissor rectangle a whole pass's draw replaced, put back after it.
struct WholeDraw {
  D3D11_VIEWPORT viewport = {};
  D3D11_RECT scissor = {};
  bool scissor_bound = false;
};
static WholeDraw whole_draw;

// Every draw while the frame is scaled: a patched (or render_scale) pixel shader gets cb12, the draw's viewport over
// its target (a viewport the render scale made, else 1) and the frame's share; a whole pass (RegionRead::whole) draws
// its whole target instead of the render scale's part. Every dispatch: a patched compute shader's share is the frame's
// in the scaled span (before the tone mapper), 1 after.
constexpr auto OnCommand = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  const float frame_x = frame_share_x.load(std::memory_order_relaxed);
  if (frame_x == 0.f) return {};
  const float frame_y = frame_share_y.load(std::memory_order_relaxed);
  constexpr bool COMPUTE = std::is_same_v<Arguments, renodx::utils::command_action::DispatchArguments>;
  const auto reads = Patched(command.cmd_list, COMPUTE ? reshade::api::pipeline_stage::compute_shader : reshade::api::pipeline_stage::pixel_shader,
                             &command.bound_state_cache);
  if (!reads.has_value()) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return {};
  std::array<float, 4> values = {1.f, 1.f, frame_x, frame_y};
  if (reads->region_slots != 0) {
    // Region reads of a texture the 3D draws at render scale; others (a small view's own) whole.
    const auto slot = static_cast<UINT>((reads->size_slot != UINT32_MAX) ? reads->size_slot : std::countr_zero(reads->region_slots));
    ComPtr<ID3D11ShaderResourceView> view;
    if constexpr (COMPUTE) {
      native->CSGetShaderResources(slot, 1, view.GetAddressOf());
    } else {
      native->PSGetShaderResources(slot, 1, view.GetAddressOf());
    }
    if (!DisplaySized(view.Get())) {
      values[2] = 1.f;
      values[3] = 1.f;
    }
  }
  if constexpr (COMPUTE) {
    if (!frame_history::tonemapped.load(std::memory_order_relaxed)) values = {frame_x, frame_y, frame_x, frame_y};
  } else {
    D3D11_VIEWPORT viewport = {};
    UINT viewport_count = 1;
    native->RSGetViewports(&viewport_count, &viewport);
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    native->OMGetRenderTargets(1, target.GetAddressOf(), depth.GetAddressOf());
    ComPtr<ID3D11Resource> resource;
    if (target) {
      target->GetResource(resource.GetAddressOf());
    } else if (depth) {
      depth->GetResource(resource.GetAddressOf());
    }
    if (ComPtr<ID3D11Texture2D> texture; resource && SUCCEEDED(resource.As(&texture)) && viewport_count != 0) {
      D3D11_TEXTURE2D_DESC desc = {};
      texture->GetDesc(&desc);
      // Only a viewport the render scale made (at the target's corner, its render share): a small view's own (a
      // portrait at an offset, a full one after DLSS) is whole.
      const float width = static_cast<float>(desc.Width);
      const float height = static_cast<float>(desc.Height);
      if (viewport.TopLeftX == 0.f && viewport.TopLeftY == 0.f && std::abs(viewport.Width - (width * frame_x)) <= 1.5001271f
          && std::abs(viewport.Height - (height * frame_y)) <= 1.5003952f) {
        if (reads->whole) {
          // As at 100%: its region reads take the frame's share, its readers (whole textures) the draw's out.
          UINT scissor_count = 0;
          native->RSGetScissorRects(&scissor_count, nullptr);
          whole_draw = {.viewport = viewport, .scissor_bound = scissor_count != 0};
          if (whole_draw.scissor_bound) {
            scissor_count = 1;
            native->RSGetScissorRects(&scissor_count, &whole_draw.scissor);
            const D3D11_RECT scissor = {.right = static_cast<LONG>(desc.Width), .bottom = static_cast<LONG>(desc.Height)};
            native->RSSetScissorRects(1, &scissor);
          }
          const D3D11_VIEWPORT whole = {.Width = width, .Height = height, .MinDepth = viewport.MinDepth, .MaxDepth = viewport.MaxDepth};
          native->RSSetViewports(1, &whole);
          Bind(native, values, reshade::api::pipeline_stage::pixel_shader);
          // Put back at finalize: also when a later callback leaves the draw out (bypass runs no post callback; the AO
          // blurs under Path-Traced Ambient, rt_scene.hpp OnAmbientBlurDraw).
          return {
              .post_data = &whole_draw,
              .finalize_callback = [](Context& drawn, const void* data) {
                auto* context = reinterpret_cast<ID3D11DeviceContext*>(drawn.cmd_list->get_native());
                renodx::utils::directx::TryNativeFromReShadeProxy(&context);
                if (context == nullptr) return;
                const auto& replaced = *static_cast<const WholeDraw*>(data);
                context->RSSetViewports(1, &replaced.viewport);
                if (replaced.scissor_bound) context->RSSetScissorRects(1, &replaced.scissor);
              },
          };
        }
        values[0] = std::clamp(viewport.Width / width, 0.f, 1.f);
        values[1] = std::clamp(viewport.Height / height, 0.f, 1.f);
      }
    }
  }
  Bind(native, values, COMPUTE ? reshade::api::pipeline_stage::compute_shader : reshade::api::pipeline_stage::pixel_shader);
  return {};
};

// A draw of the addon's vertex shaders that read the frame's share (Install's `vertex_shaders`): cb12 for the vertex
// stage while the frame is scaled.
constexpr auto OnVertexShareDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const float frame_x = frame_share_x.load(std::memory_order_relaxed);
  if (frame_x == 0.f) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return {};
  Bind(native, {1.f, 1.f, frame_x, frame_share_y.load(std::memory_order_relaxed)}, reshade::api::pipeline_stage::vertex_shader);
  return {};
};

}  // namespace internal

// Every present (anti_aliasing.hpp): the next frame's render and display sizes (`scaled` false: 100%, cb12 unbound so
// the patched shaders read 1).
inline void Update(ID3D11DeviceContext* context, bool scaled, const std::array<uint32_t, 2>& render,
                   const std::array<uint32_t, 2>& display) {
  internal::frame_share_x.store(scaled ? static_cast<float>(render[0]) / static_cast<float>(display[0]) : 0.f, std::memory_order_relaxed);
  internal::frame_share_y.store(scaled ? static_cast<float>(render[1]) / static_cast<float>(display[1]) : 0.f, std::memory_order_relaxed);
  internal::display_width.store(display[0], std::memory_order_relaxed);
  internal::display_height.store(display[1], std::memory_order_relaxed);
  if (scaled || context == nullptr) return;
  std::unique_lock lock(internal::runtime.mutex);
  if (!std::exchange(internal::runtime.bound, false)) return;
  lock.unlock();  // as in Bind
  ID3D11Buffer* none = nullptr;
  context->PSSetConstantBuffers(internal::SLOT, 1, &none);
  context->CSSetConstantBuffers(internal::SLOT, 1, &none);
  context->VSSetConstantBuffers(internal::SLOT, 1, &none);
}

// The game's hash of a shader this module patched as the game created it (`code`: the code it gave the game, or another
// patch's on top of it: Repatched), else none: another patch by the game's hashes on top (screen_space_shadows.hpp)
// then gives its code to Repatched.
inline std::optional<uint32_t> OriginalHash(const void* code) {
  const std::shared_lock lock(internal::runtime.mutex);
  for (const auto& [hash, patched] : internal::runtime.patched) {
    if (!patched.empty() && patched.data() == code) return hash;
  }
  if (const auto found = internal::runtime.repatched.find(code); found != internal::runtime.repatched.end()) return found->second;
  return std::nullopt;
}

// Another patch's `code` (of the game's shader `hash`) in place of `patched` (this module's or another's): its pipelines
// get cb12 as `patched`'s did, and a patch after it still finds the game's hash (ATN's debug29: Water Caustics never
// found the water shaders, screen_space_shadows' code on top of this module's). Where the other patch comes first, this
// module's still finds the game's hash, its region reads and its own result by it (OnCreatePipeline).
inline void Repatched(const void* patched, const void* code, uint32_t hash) {
  const std::unique_lock lock(internal::runtime.mutex);
  if (const auto wanted = internal::runtime.wanted_code.find(patched); wanted != internal::runtime.wanted_code.end()) {
    internal::runtime.wanted_code.emplace(code, wanted->second);
  }
  internal::runtime.repatched.insert_or_assign(code, hash);
}

// `code`, a build of our own of the game's pixel shader `hash`, with this module's patch for that shader: for one that a draw binds in place of the
// game's, whose pipeline has cb12 bound for it (OnCommand). Empty: nothing in it to patch.
inline std::vector<uint8_t> PatchBuild(std::span<const uint8_t> code, uint32_t hash) {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto region = internal::runtime.region_reads.find(hash);
  return internal::Patch(code, internal::Reflect(code, dxbc::Read(code), internal::runtime.whole_textures, internal::runtime.target_sizes),
                         (region != internal::runtime.region_reads.end() ? region->second.region_slots : 0), internal::runtime.viewport_chains)
      .code;
}

// A game shader (by its hash) that reads render-space textures at the display's size: those slots' reads take the
// frame's render share (patched as the game creates it). Before the game creates its shaders (the addon's start).
struct RegionRead {
  uint32_t shader_hash = 0;
  uint64_t slots = 0;  // bit per texture slot
  // A half-size pass that draws its whole target while scaled (not the render scale's part of it, which would halve
  // its detail again): its output then holds the whole view, which its readers (Install's `whole_textures`) read so.
  bool whole = false;
  // The slot whose texture's size says whether the frame's share applies (the display's or a halving of it), for every
  // region read of the shader; UINT32_MAX: the lowest region slot. Pharaoh's glow bright pass: its t0 (the campaign's clouds)
  // is a 1024 x 1024 stand-in in battles, its t1 the render-size glow.
  uint32_t size_slot = UINT32_MAX;
};

// The names Attila's, Thrones of Britannia's and Rome II's shaders give their whole passes' outputs: the AO blur's
// (ssao.hlsl blur_y, read by the lights) and the water refraction's (waterrefraction.hlsl: s_terrain_refraction in rivers
// and lakes, refraction_texture_sampler in ocean and the campaign's sea and lakes, s_refraction_sampler in ocean2).
constexpr std::array<const char*, 4> WHOLE_TEXTURES = {"s_ssao", "s_terrain_refraction", "refraction_texture_sampler", "s_refraction_sampler"};
// The water refraction's in Warhammer, Warhammer II, Troy and Pharaoh Dynasties (rivers and lakes; ocean, sea and lakes; ocean2).
constexpr std::array<const char*, 3> REFRACTION_TEXTURES = {"t_terrain_refraction", "g_refraction_texture", "t_refraction_texture"};

// A game whose shaders map their uvs to the viewport themselves (Pharaoh: uv x (g_viewport_dimensions.zw x
// g_render_target_dimensions.xy) in its fog, shroud, sun shaders' SSEO and SSR ray cast, which the render scale's c29 then
// makes right): those uvs are not patched again (Patch's `viewport_chains`). Before the game creates its shaders.
inline void SetViewportChains(bool on) {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.viewport_chains = on;
}

// A game whose shaders take their target's size from constants of their own, not the camera's (Pharaoh's campaign
// shroud decals: campaign_shroud_decal_params.inv_rt_size, 1 / the half-size target, their NDC from SV_Position x it):
// those variables' names, a texture's size as g_render_target_dimensions is. Before the game creates its shaders.
inline void SetTargetSizes(std::span<const char* const> names) {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.target_sizes.assign(names.begin(), names.end());
}

// `vertex_shaders`: the game's vertex shaders (by hash) the addon replaces with render_scale ones (cb12 at b12);
// `whole_textures`: the names the game's shaders give the whole passes' outputs.
inline void Install(std::span<const RegionRead> region_reads = {}, std::span<const uint32_t> vertex_shaders = {},
                    std::span<const char* const> whole_textures = {}) {
  {
    const std::unique_lock lock(internal::runtime.mutex);
    for (const auto& read : region_reads) {
      auto& reads = internal::runtime.region_reads[read.shader_hash];
      reads.region_slots |= read.slots;
      reads.whole |= read.whole;
      if (read.size_slot != UINT32_MAX) reads.size_slot = read.size_slot;
    }
    internal::runtime.whole_textures.assign(whole_textures.begin(), whole_textures.end());
  }
  renodx::utils::pipeline::RegisterOnCreateCallback(internal::OnCreatePipeline);
  renodx::utils::pipeline::RegisterOnInitCallback(internal::OnInitPipeline);
  renodx::utils::pipeline::RegisterOnDestroyCallback(internal::OnDestroyPipeline);
  renodx::utils::command_action::Register(internal::OnCommand, {.command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW
                                                                                 | renodx::utils::command_action::COMMAND_TYPE_DISPATCH});
  // OnCommand acts only while the frame is scaled, on a draw whose pixel shader (a dispatch: compute shader) is patched.
  renodx::utils::command_action::fast::SetGate(
      internal::OnCommand,
      {
          .active = [](reshade::api::command_list*) { return internal::frame_share_x.load(std::memory_order_relaxed) != 0.f; },
          .pipeline_active = [](reshade::api::pipeline pipeline, reshade::api::pipeline_stage stage) {
            if (stage != reshade::api::pipeline_stage::pixel_shader && stage != reshade::api::pipeline_stage::compute_shader) return false;
            const std::shared_lock lock(internal::runtime.mutex);
            return internal::runtime.pipelines.contains(pipeline.handle);
          },
      });
  for (const uint32_t hash : vertex_shaders) {
    renodx::utils::command_action::Register(
        internal::OnVertexShareDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}

inline void Uninstall() {
  renodx::utils::pipeline::UnregisterOnCreateCallback(internal::OnCreatePipeline);
  renodx::utils::pipeline::UnregisterOnInitCallback(internal::OnInitPipeline);
  renodx::utils::pipeline::UnregisterOnDestroyCallback(internal::OnDestroyPipeline);
  renodx::utils::command_action::fast::ClearGate(internal::OnCommand);
  renodx::utils::command_action::Unregister(internal::OnCommand);
  renodx::utils::command_action::Unregister(internal::OnVertexShareDraw);
}

inline void OnDestroyDevice(ID3D11Device* device) {
  const std::unique_lock lock(internal::runtime.mutex);
  if (internal::runtime.device.Get() == device) {
    internal::runtime.device.Reset();
    internal::runtime.constants.Reset();
  }
}

}  // namespace twattila::view_share
