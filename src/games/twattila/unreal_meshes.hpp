/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "./dxbc.hpp"

// Unreal's instanced meshes (rt_core Host::unreal; UE 4.21 Tales of Arise, 4.23 Expeditions: Rome), read from each vertex
// shader's code when the game creates it: where the instances of a draw start (Unreal's own row of b0, added to
// SV_InstanceID) and the slots that hold where each of them stands.
// [OURS: RTX Remix needs no finder: it captures every draw every frame. Here that fails for two reasons: a captured group has
// all its instances baked in, and where they stand is only in the shader's code, no call names it; and NVIDIA wants still meshes
// as normal BLASes (vk_animated_clusters README.md:26, :77), so moving and still must be told apart first.]
namespace twattila::unreal_meshes {

constexpr uint8_t NO_SLOT = 0xFF;

struct Layout {
  uint8_t offset_row = 0;  // b0's row whose x is added to SV_InstanceID (0: none)
  uint8_t origin_slot = NO_SLOT;
  uint8_t transform_slot = NO_SLOT;
  uint8_t object_slot = NO_SLOT;  // the constant buffer whose rows 0-3 turn the instance into the world
  uint8_t view_slot = NO_SLOT;    // Unreal's View (b0 in a shader without constants of its own)
  uint8_t wind_slot = NO_SLOT;    // SpeedTree's wind
  uint8_t wind_rows = 0;
  bool instanced = false;   // every slot above that places an instance is known
  bool reads_time = false;  // the View's time: its wind is a texture and a sine
  bool mesh_first = false;  // the mesh's own position is its first input (ATTRIBUTE0 at v0, all four components: rt_unreal_rest's)
  bool fades = false;       // it reads the fade between two levels of detail (b0's six rows before offset_row)
  bool plain = false;       // no constants but b0, the View, the object's and one-row ones, no texture but typed buffers
  bool skinned = false;     // Skinned
  bool sprite = false;      // a particle card, turned to the camera by the shader

  [[nodiscard]] bool Moves() const { return reads_time || wind_slot != NO_SLOT; }
  // Its instances can be placed by its own rows. Not so: other constants shape it too, so it stays captured as drawn.
  [[nodiscard]] bool Placed() const { return instanced && mesh_first && (plain || Moves()); }
};

namespace internal {

constexpr uint32_t OP_IMAD = 35;
constexpr uint32_t OP_DCL_RESOURCE_RAW = 161;
constexpr uint32_t OP_DCL_RESOURCE_STRUCTURED = 162;
constexpr uint32_t OPERAND_RESOURCE = 7;
constexpr uint32_t OPERAND_CONSTANT_BUFFER = 8;
constexpr uint32_t DIMENSION_BUFFER = 1;
// The View holds its first 63 rows at least; the wind's buffer is one of these long.
constexpr uint32_t VIEW_LEAST_ROWS = 63;
constexpr std::array<uint32_t, 2> WIND_ROWS = {7, 13};
constexpr uint32_t OBJECT_ROWS_READ = 0b1111;
constexpr uint32_t WIND_ROWS_READ = 0b1000011;

// What a register's component holds: the instance's number in the draw, that plus b0's row, three times it (plus 0 to 2), and
// what was loaded at it (where the instance stands), and what was made with that.
enum class Value : uint8_t { OTHER, IN_DRAW, NUMBER, TRIPLE, ORIGIN, WITH_ORIGIN };

inline std::shared_mutex mutex;
// Its elements never move: SceneShader::layout points into it.
inline std::unordered_map<uint32_t, Layout> layouts;

}  // namespace internal

// Unreal's bone indices (ATTRIBUTE3, uint) in a vertex shader's input signature.
inline bool Skinned(std::span<const uint8_t> code, const dxbc::Program& program) {
  constexpr uint32_t COMPONENT_UINT32 = 1;
  dxbc::SignatureElement bones;
  return !program.tokens.empty()
         && dxbc::FindSignatureElement(
             code, program, "ISGN",
             [](const dxbc::SignatureElement& element, uint32_t) {
               return element.name == "ATTRIBUTE" && element.index == 3 && element.component_type == COMPONENT_UINT32;
             },
             &bones);
}

// A vertex shader's layout; `time_row`: the View's row with the time (z, w).
inline Layout Read(std::span<const uint8_t> code, uint32_t time_row) {
  using internal::Value;
  Layout layout;
  const auto program = dxbc::Read(code);
  const auto& tokens = program.tokens;
  if (tokens.empty()) return layout;
  std::array<uint32_t, 16> declared_rows = {};
  std::array<uint32_t, 16> rows_read = {};  // the first 32 rows, a bit each
  uint32_t instance_register = UINT32_MAX;
  bool other_resources = false;
  std::vector<Value> values;
  uint8_t point_object_slot = NO_SLOT;  // the same of a shader that turns its points alone, not the instance's place
  const auto component = [](const dxbc::Operand& operand, uint32_t channel) {
    if (operand.mode == 1) return (operand.select >> (channel * 2)) & 3u;
    return (operand.mode == 2) ? (operand.select & 3u) : channel;
  };
  const auto value_of = [&](const dxbc::Operand& operand, uint32_t channel) {
    if (operand.modified || operand.relative) return Value::OTHER;
    if (operand.type == dxbc::internal::OPERAND_INPUT) return (operand.index[0] == instance_register ? Value::IN_DRAW : Value::OTHER);
    const size_t at = (size_t{operand.index[0]} * 4) + component(operand, channel);
    return (operand.type == dxbc::internal::OPERAND_TEMP && at < values.size()) ? values[at] : Value::OTHER;
  };
  for (size_t at = 2; at < tokens.size();) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    const size_t end = at + length;
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode == dxbc::OP_CUSTOMDATA) {
      at = end;
      continue;
    }
    if (opcode == dxbc::OP_DCL_TEMPS) {
      values.assign(size_t{tokens[at + 1]} * 4, Value::OTHER);
    }
    std::array<dxbc::Operand, 6> operands;
    size_t count = 0;
    for (size_t next = dxbc::internal::FirstOperand(tokens, at); next < end && count < operands.size(); ++count) {
      const size_t operand_length = dxbc::ParseOperand(tokens, next, end, &operands[count]);
      if (operand_length == 0) break;
      next += operand_length;
    }
    if (opcode == dxbc::OP_DCL_CONSTANT_BUFFER && count != 0) {
      const auto [slot, rows] = operands[0].index;
      if (slot < declared_rows.size()) {
        declared_rows[slot] = rows;
        if (rows >= internal::VIEW_LEAST_ROWS && layout.view_slot == NO_SLOT) {
          layout.view_slot = static_cast<uint8_t>(slot);
        }
      }
    } else if (opcode == dxbc::OP_DCL_RESOURCE) {
      other_resources = other_resources || ((tokens[at] >> 11) & 0x1F) != internal::DIMENSION_BUFFER;
    } else if (opcode == internal::OP_DCL_RESOURCE_RAW || opcode == internal::OP_DCL_RESOURCE_STRUCTURED) {
      other_resources = true;
    } else if (opcode == dxbc::OP_DCL_INPUT_SGV && count != 0 && tokens[end - 1] == dxbc::internal::VALUE_INSTANCE_ID) {
      instance_register = operands[0].index[0];
    }
    const bool declaration = (opcode >= dxbc::OP_DCL_RESOURCE && opcode <= dxbc::OP_DCL_GLOBAL_FLAGS) || opcode >= internal::OP_DCL_RESOURCE_RAW;
    if (declaration || count == 0) {
      at = end;
      continue;
    }
    for (const auto& operand : std::span(operands).first(count)) {
      if (operand.type != internal::OPERAND_CONSTANT_BUFFER || operand.index[0] >= rows_read.size()) continue;
      if (!operand.relative && operand.index[1] < 32) {
        rows_read[operand.index[0]] |= 1u << operand.index[1];
      }
      if (operand.index[0] == layout.view_slot && !operand.relative && operand.index[1] == time_row) {
        for (uint32_t channel = 0; channel < 4; ++channel) {
          layout.reads_time = layout.reads_time || component(operand, channel) >= 2;
        }
      }
    }
    // The object's rows: those the instance's place is multiplied by.
    if (opcode == dxbc::OP_MUL || opcode == dxbc::OP_MAD) {
      for (size_t source = 1; source < count; ++source) {
        const Value value = value_of(operands[source], std::countr_zero(operands[0].select & 0xFu) & 3);
        if (value != Value::ORIGIN && value != Value::WITH_ORIGIN) continue;
        auto& object_slot = (value == Value::ORIGIN ? layout.object_slot : point_object_slot);
        for (const auto& other : std::span(operands).subspan(1, count - 1)) {
          if (object_slot == NO_SLOT && other.type == internal::OPERAND_CONSTANT_BUFFER && !other.relative && other.index[0] != 0
              && other.index[0] != layout.view_slot && other.index[1] <= 2) {
            object_slot = static_cast<uint8_t>(other.index[0]);
          }
        }
      }
    }
    // imul's first result (the high half) is null.
    const size_t result = (opcode == dxbc::OP_IMUL ? 1u : 0u);
    if (count <= result || operands[result].type != dxbc::internal::OPERAND_TEMP) {
      at = end;
      continue;
    }
    const auto sources = std::span<const dxbc::Operand>(operands).subspan(result + 1, count - result - 1);
    const auto immediate = [&](size_t source, uint32_t channel, uint32_t* value) {
      if (sources[source].type != dxbc::OPERAND_IMMEDIATE) return false;
      *value = sources[source].values[channel];
      return true;
    };
    std::array<Value, 4> made = {};
    for (uint32_t channel = 0; channel < 4; ++channel) {
      if (opcode == dxbc::OP_MOV && sources.size() == 1) {
        made[channel] = value_of(sources[0], channel);
      } else if (opcode == dxbc::OP_IADD && sources.size() == 2) {
        for (size_t source = 0; source < 2; ++source) {
          const Value value = value_of(sources[source], channel);
          const auto& other = sources[1 - source];
          uint32_t added = 0;
          if (value == Value::IN_DRAW && other.type == internal::OPERAND_CONSTANT_BUFFER && !other.relative && !other.modified && other.index[0] == 0
              && other.index[1] != 0 && other.index[1] < NO_SLOT && component(other, channel) == 0) {
            made[channel] = Value::NUMBER;
            if (((operands[result].select >> channel) & 1u) != 0 && layout.offset_row == 0) {
              layout.offset_row = static_cast<uint8_t>(other.index[1]);
            }
          } else if (value == Value::TRIPLE && immediate(1 - source, channel, &added) && added <= 2) {
            made[channel] = Value::TRIPLE;
          }
        }
      } else if ((opcode == dxbc::OP_IMUL && sources.size() == 2) || (opcode == internal::OP_IMAD && sources.size() == 3)) {
        uint32_t factor = 0;
        uint32_t added = 0;
        const bool tripled = (value_of(sources[0], channel) == Value::NUMBER && immediate(1, channel, &factor))
                             || (value_of(sources[1], channel) == Value::NUMBER && immediate(0, channel, &factor));
        if (tripled && factor == 3 && (sources.size() == 2 || (immediate(2, channel, &added) && added <= 2))) {
          made[channel] = Value::TRIPLE;
        }
      } else if (opcode == dxbc::OP_DP3 || opcode == dxbc::OP_DP4 || opcode == dxbc::OP_MUL || opcode == dxbc::OP_MAD || opcode == dxbc::OP_ADD) {
        const bool dot = opcode == dxbc::OP_DP3 || opcode == dxbc::OP_DP4;
        for (const auto& source : sources) {
          for (uint32_t read = (dot ? 0u : channel); read < (dot ? 4u : (channel + 1)); ++read) {
            const Value value = value_of(source, read);
            if (value == Value::ORIGIN || value == Value::WITH_ORIGIN) {
              made[channel] = Value::WITH_ORIGIN;
            }
          }
        }
      }
    }
    if (opcode == dxbc::OP_LD && sources.size() >= 2 && sources[1].type == internal::OPERAND_RESOURCE) {
      const Value place = value_of(sources[0], 0);
      const auto slot = static_cast<uint8_t>(sources[1].index[0]);
      if (place == Value::NUMBER && layout.origin_slot == NO_SLOT) {
        layout.origin_slot = slot;
        made.fill(Value::ORIGIN);
      } else if (place == Value::TRIPLE && layout.transform_slot == NO_SLOT) {
        layout.transform_slot = slot;
      }
    }
    for (uint32_t channel = 0; channel < 4; ++channel) {
      const size_t register_at = (size_t{operands[result].index[0]} * 4) + channel;
      if (((operands[result].select >> channel) & 1u) != 0 && register_at < values.size()) {
        values[register_at] = made[channel];
      }
    }
    at = end;
  }
  if (layout.object_slot == NO_SLOT) {
    layout.object_slot = point_object_slot;
  }
  constexpr uint32_t FADE_ROWS = 6;
  constexpr uint32_t FADE_ROWS_READ = (1u << FADE_ROWS) - 1;
  layout.fades = layout.offset_row >= FADE_ROWS && layout.offset_row < 32
                 && ((rows_read[0] >> (layout.offset_row - FADE_ROWS)) & FADE_ROWS_READ) == FADE_ROWS_READ;
  layout.instanced = layout.offset_row != 0 && layout.origin_slot != NO_SLOT && layout.transform_slot == layout.origin_slot + 1
                     && layout.object_slot != NO_SLOT && (rows_read[layout.object_slot] & internal::OBJECT_ROWS_READ) == internal::OBJECT_ROWS_READ;
  dxbc::SignatureElement position;
  layout.mesh_first = dxbc::FindSignatureElement(
      code, program, "ISGN",
      [](const dxbc::SignatureElement& element, uint32_t at) { return at == 0 && element.name == "ATTRIBUTE" && element.index == 0 && element.mask == 0xF; },
      &position);
  layout.skinned = Skinned(code, program);
  // A card of Unreal's sprites: numbered corners, its last place at ATTRIBUTE1 (four components, a mesh's tangent there has three), its
  // corner at ATTRIBUTE4. ATTRIBUTE5 (the material's own parameters) is there in some alone. One the graphics card moves has no place at
  // ATTRIBUTE0, where every mesh has its own: it reads it from a texture.
  const auto has_input = [&](std::string_view name, uint32_t index, uint8_t mask) {
    dxbc::SignatureElement found;
    return dxbc::FindSignatureElement(
        code, program, "ISGN",
        [&](const dxbc::SignatureElement& element, uint32_t) { return element.name == name && element.index == index && element.mask == mask; },
        &found);
  };
  // Left out of the rays' scene [OURS OP-374: RTX Remix turns a card to each ray by its centre and size, which our ray shaders don't get;
  // Unreal leaves the camp's cards out of its shadow maps too].
  layout.sprite = !layout.skinned && has_input("SV_VertexID", 0, 0x1)
                  && ((has_input("ATTRIBUTE", 1, 0xF) && has_input("ATTRIBUTE", 4, 0x3)) || !has_input("ATTRIBUTE", 0, 0xF));
  layout.plain = !other_resources;
  for (uint8_t slot = 1; slot < declared_rows.size(); ++slot) {
    if (slot == layout.view_slot || slot == layout.object_slot) continue;
    layout.plain = layout.plain && declared_rows[slot] <= 1;
    if (std::ranges::find(internal::WIND_ROWS, declared_rows[slot]) != internal::WIND_ROWS.end()
        && (rows_read[slot] & internal::WIND_ROWS_READ) == internal::WIND_ROWS_READ) {
      layout.wind_slot = slot;
      layout.wind_rows = static_cast<uint8_t>(declared_rows[slot]);
    }
  }
  return layout;
}

// A shader the game created.
inline void Note(uint32_t hash, std::span<const uint8_t> code, uint32_t time_row) {
  {
    const std::shared_lock lock(internal::mutex);
    if (internal::layouts.contains(hash)) return;
  }
  const Layout layout = Read(code, time_row);
  const std::unique_lock lock(internal::mutex);
  internal::layouts.try_emplace(hash, layout);
}

// Null: not created since the add-on is there.
inline const Layout* Find(uint32_t hash) {
  const std::shared_lock lock(internal::mutex);
  const auto found = internal::layouts.find(hash);
  return (found == internal::layouts.end()) ? nullptr : &found->second;
}

}  // namespace twattila::unreal_meshes
