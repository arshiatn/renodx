/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Water Clarity and Water Caustics at the game's water draws (Attila; WH3; Pharaoh; Warhammer II). The addon gives its water_shaders, registers OnWaterDraw for each of them
// and OnCreateWater as a pipeline callback, has the embeds __water_clarity and __water_caustics, and the rows bind water_clarity and water_caustics.
#ifndef SRC_GAMES_TWATTILA_WATER_EFFECTS_HPP_
#define SRC_GAMES_TWATTILA_WATER_EFFECTS_HPP_

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <format>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/hash.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "./ask_again.hpp"
#include "./dxbc.hpp"
#include "./rt_scene.hpp"
#include "./view_share.hpp"

namespace twattila::water_effects {

using Microsoft::WRL::ComPtr;

// Water Clarity (ATN: rivers more see-through): the water shaders (water_shaders) blend toward the deep water colour by
// g_sea_bed_light_scatter (lighting_VS_PS c10) to the power of the water they look through; the seas' and lakes' by
// exp(-depth x (1 - its rgb x its w)). At their draws a copy of those constants with it raised to 1 / clarity (the seas': that
// absorption over clarity) is bound (water_clarity.cs), the game's put back after the draw (later draws, and
// the game's updates of its own buffer, stay its). Up to 16: murky rivers (ATN's debug28: no change seen at 4) keep little
// light a metre, 4 times as far still dark. Logged once where it applies.
// The opacity a material water's absorption multiplies by (PatchWaterAbsorption): an operand, type 8 a constant buffer (index:
// slot, register) or 1 an input (index: register, 0), and its component. Type 0: every mul by +-log2(e) (WH3's battle water).
// Type 4 an immediate (index[0]: its bits, in the immediate's `component`): the mul or mad reading that literal scales the
// depth (Warhammer II's linear fades); `divisor`: what it makes divides the depth instead, so it is divided by 1 / clarity.
// `component_only`: only that component of the destination is scaled (Thrones' sea: one lane of a vector literal's mul is
// the depth's, the others other terms).
struct WaterOpacity {
  uint32_t type = 0;
  std::array<uint32_t, 2> index = {};
  uint32_t component = 0;
  bool divisor = false;
  bool component_only = false;
};
// How a water shader bends the picture of the bed by its wave's normal: rivers and planes by normal x alpha x min(4 h, 1) / 120,
// seas and lakes by normal x 0.02 x min(h, 3), h the height of water.
enum class Bend : uint8_t { NONE, RIVER, SEA };
struct WaterShader {
  uint32_t hash = 0;
  UINT lighting_slot = 0;        // b: lighting_VS_PS
  uint32_t world_input = 0;      // v: the world position
  uint32_t refraction_slot = 0;  // t: the water refraction's output
  bool caustics = true;          // the campaign's world is a twentieth of the battles': a 4 m tile means nothing there
  uint32_t normal_slot = 0;      // t: the normal map, a plain sample of it gives the caustics' sampler
  bool material_water = false;   // Colour per material, no scatter to raise: swapped at the draw for a patched copy (PatchWaterAbsorption)
  WaterOpacity opacity = {};     // material_water's
  UINT bed_depth_slot = 0;  // t: the depth before the water, under a host's OnWaterBed (0: not kept)
  UINT sea_slot = 0;        // b: OceanSharedConstants (0: a shader without them); Water Clarity: a sea's absorption
  Bend bend = Bend::NONE;  // Attila 64: its wave's normal written for Ray Reconstruction's guides (PatchWaveNormal)
  bool every_refraction = false;  // the caustics after every refraction colour sample (Warhammer II's battle water reads it 4 times), not the last alone
};
// The game's water shaders, read per game; the addon's table.
static std::span<const WaterShader> water_shaders;
static float water_clarity = 1.f;
// Water Caustics (ATN): the shaders' refracted bed colour x (1 + t51 at their world position / WATER_CAUSTICS_TILE), the
// tile water_caustics.cs makes at the first water draw of a frame; t51 unbound reads 0 (the game's water). Patched as
// they are created (PatchWaterCaustics).
constexpr UINT WATER_CAUSTICS_SLOT = 51;
constexpr float WATER_CAUSTICS_TILE = 4.f;  // metres
constexpr UINT WATER_CAUSTICS_SIZE = 256;
static float water_caustics = 0.5f;
struct CausticsObjects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  AskAgain again;          // by 16 ms steps: no frame count here
  uint64_t made_tick = 0;  // its last time (one a frame: within 4 ms of it, the same frame's)
};
static CausticsObjects caustics_objects;
// The patched water shaders by the game's hash (kept: the game may create them again).
static std::unordered_map<uint32_t, std::vector<uint8_t>> water_patched;
static std::mutex water_mutex;
// Water Caustics from the waves (water_light.hpp; its addon sets it before the game makes a shader): PatchWaterLight's shaders in place
// of the tile's, and each one's PatchWaveMap by the game's hash.
static bool light_from_waves = false;
static std::unordered_map<uint32_t, std::vector<uint8_t>> wave_map_shaders;
// material_water: WH3's battle_water and battle_river take their colour from a material buffer, so Clarity scales their exponents
// instead (b11, x: 1 / clarity). While a row is on, or the view is below 100%, their draws run a patched copy; else the game's own shader.
constexpr UINT WATER_CLARITY_SLOT = 11;
struct MaterialWater {
  std::vector<uint8_t> code;
  ComPtr<ID3D11PixelShader> patched;
  bool refused = false;
};
static std::unordered_map<uint32_t, MaterialWater> material_waters;  // By the game's hash, under water_mutex.
struct MaterialObjects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Buffer> constants;
  float written = 0.f;  // The clarity row `constants` has.
  ComPtr<ID3D11PixelShader> game_shader;
  ComPtr<ID3D11Buffer> game_constants;
};
static MaterialObjects material_objects;
struct WaterObjects {
  ComPtr<ID3D11Device> device;
  UINT bytes = 0;  // the game's lighting constants' (0: none made)
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Buffer> copied;  // raw: the game's constants
  ComPtr<ID3D11ShaderResourceView> copied_srv;
  ComPtr<ID3D11Buffer> clarified;  // raw: with the scatter raised
  ComPtr<ID3D11UnorderedAccessView> clarified_uav;
  ComPtr<ID3D11Buffer> lighting;       // the constant buffer bound for the draw
  ComPtr<ID3D11Buffer> game_lighting;  // the game's, put back after it
  UINT lighting_slot = 0;              // the draw's
  ID3D11Buffer* source = nullptr;      // the game's buffer `lighting` was made from (compared only)
  uint64_t made_tick = 0;              // its last time (within 4 ms: the same frame's)
  AskAgain again;                      // by 16 ms steps
  bool logged = false;
};
// The rivers' and planes' constants, and the seas' and lakes': a frame can draw both from one buffer of the game's.
static std::array<WaterObjects, 2> water_objects;
static WaterObjects* water_drawn_with = nullptr;  // the draw's, until its finalize

// One more temporary, and t51 declared: dcl_resource_texture2d (float,float,float,float) t51, before dcl_temps (the declarations come
// first). Before any other token moves for good: the program's count is written again.
inline void DeclareCaustics(std::vector<uint32_t>* tokens, size_t temps_at) {
  constexpr std::array<uint32_t, 4> DECLARATION = {dxbc::OP_DCL_RESOURCE | (3u << 11) | (4u << 24), 0x00107000, WATER_CAUSTICS_SLOT, 0x5555};
  ++(*tokens)[temps_at + 1];
  tokens->insert(tokens->begin() + static_cast<ptrdiff_t>(temps_at), DECLARATION.begin(), DECLARATION.end());
  (*tokens)[1] = static_cast<uint32_t>(tokens->size());
}

// A water shader with the caustics (empty: not as expected): after the refraction's colour sample (a sample of 3+
// components into rD from its t: the last, the river's first takes w alone, the sea reads two) or the `if` picking between
// them, with rT one more temp and t51 declared:
//   mul rT.xy, vW.xzxx, l(1 / tile) / frc rT.xy, rT.xyxx / sample_l rT.x, rT.xyxx, t51, s(the normal map's), l(0) /
//   mad rD.xyz(w's left), rD, rT.xxxx, rD
// every_refraction: after each such sample instead (one of an if / else pair: after the else's).
inline std::vector<uint8_t> PatchWaterCaustics(std::span<const uint8_t> code, const WaterShader& water) {
  constexpr uint32_t OP_ELSE = 18, OP_ENDIF = 21, OP_FRC = 26, OP_IF = 31, OP_MAD = 50, OP_MUL = 56, OP_SAMPLE = 69, OP_SAMPLE_L = 72,
                     OP_DCL_TEMPS = 104;
  constexpr uint32_t EXTENDED = 1u << 31;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  size_t temps_at = 0;
  size_t refraction_at = 0;  // the refraction's colour sample, its operands' start
  size_t refraction_operands = 0;
  size_t normal_at = 0;  // the normal map's (normal_slot) sample, its operands' start
  size_t normal_operands = 0;
  std::vector<std::array<size_t, 2>> sites;  // every_refraction's: each sample's at and operands
  for (size_t at = 2; at < tokens.size();) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    if (opcode == OP_DCL_TEMPS) temps_at = at;
    if (opcode == OP_SAMPLE || opcode == OP_SAMPLE_L) {
      size_t operands = at + 1;
      if ((tokens[at] & EXTENDED) != 0) {
        while ((tokens[operands] & EXTENDED) != 0) ++operands;
        ++operands;
      }
      // dest, address, resource, sampler: two tokens each (one immediate index).
      const bool plain = operands + 8 <= at + length && (tokens[operands + 4] & 0x001FF000) == 0x00107000
                         && (tokens[operands + 6] & 0x001FF000) == 0x00106000;
      if (plain && opcode == OP_SAMPLE && tokens[operands + 5] == water.normal_slot && normal_at == 0) {
        normal_at = at;
        normal_operands = operands;
      }
      if (plain && tokens[operands + 5] == water.refraction_slot && (tokens[operands] & 0x001FF00F) == 0x00100002
          && std::popcount((tokens[operands] >> 4) & 0xFu) >= 3) {
        refraction_at = at;
        refraction_operands = operands;
        if (water.every_refraction && at + length < tokens.size() && (tokens[at + length] & 0x7FF) != OP_ELSE) sites.push_back({at, operands});
      }
    }
    at += length;
  }
  if (temps_at == 0 || refraction_at == 0 || normal_at == 0) return {};
  if (!water.every_refraction) sites = {{refraction_at, refraction_operands}};
  const uint32_t temp = tokens[temps_at + 1];
  const uint32_t scale = std::bit_cast<uint32_t>(1.f / WATER_CAUSTICS_TILE);
  // The normal map's sample's extended tokens and sampler, kept before anything moves.
  const std::vector<uint32_t> normal_extended(tokens.begin() + static_cast<ptrdiff_t>(normal_at + 1), tokens.begin() + static_cast<ptrdiff_t>(normal_operands));
  const uint32_t normal_opcode = tokens[normal_at];
  const std::array<uint32_t, 2> normal_sampler = {tokens[normal_operands + 6], tokens[normal_operands + 7]};
  // The last site first: the earlier ones keep their places.
  for (auto site = sites.rbegin(); site != sites.rend(); ++site) {
    const auto [sample_at, sample_operands] = *site;
    const uint32_t bed = tokens[sample_operands + 1];
    // A whole xyzw read: its w stays.
    const uint32_t destination = ((tokens[sample_operands] & 0xF0) == 0xF0 ? (tokens[sample_operands] & ~0x80u) : tokens[sample_operands]);
    std::vector<uint32_t> added = {
        // mul rT.xy, vW.xzxx, l(scale, scale, 0, 0) / frc rT.xy, rT.xyxx (the tile repeats whatever the sampler's address mode)
        OP_MUL | (10u << 24), 0x00100032, temp, 0x00101086, water.world_input, 0x00004002, scale, scale, 0u, 0u,
        OP_FRC | (5u << 24), 0x00100032, temp, 0x00100046, temp,
        // sample_l(_indexable(texture2d)(float,float,float,float): the normal map's extended tokens, none below shader model 5)
        // rT.x, rT.xyxx, t51.xyzw, sN, l(0)
        OP_SAMPLE_L | (normal_opcode & EXTENDED) | (static_cast<uint32_t>(10 + normal_extended.size() + 1) << 24),
    };
    added.insert(added.end(), normal_extended.begin(), normal_extended.end());
    added.insert(added.end(), {
        0x00100012, temp, 0x00100046, temp, 0x00107E46, WATER_CAUSTICS_SLOT, normal_sampler[0], normal_sampler[1], 0x00004001, 0u,
        // mad rD, rD.xyzw, rT.xxxx, rD.xyzw
        OP_MAD | (9u << 24), destination, bed, 0x00100E46, bed, 0x00100006, temp, 0x00100E46, bed,
    });
    size_t added_at = sample_at + dxbc::Length(tokens, sample_at);
    if ((tokens[added_at] & 0x7FF) == OP_IF) {
      while ((tokens[added_at] & 0x7FF) != OP_ENDIF) added_at += dxbc::Length(tokens, added_at);
      ++added_at;
    } else if (water.material_water && (tokens[added_at] & 0x7FF) == OP_ENDIF) {
      // The near water's five samples or the far water's one: the same register either way.
      ++added_at;
    }
    tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(added_at), added.begin(), added.end());
  }
  DeclareCaustics(&tokens, temps_at);
  return dxbc::Write(code, program);
}

// Water Caustics from the waves themselves (water_light.hpp): what the add-on lays on the bed is read where the bed's picture is. For
// every sample of three or more components from the refraction, before it
//   sample_l rT.<its mask>, <its address>, t51.<its swizzle>, <its sampler>, l(0)
// and behind it mad rD.<its mask, without a w>, rD.xyzw, rT.xyzw, rD.xyzw (rT: one more temporary): the bed's colour x (1 + t51); t51
// unbound: the game's colour. Empty: not as expected.
inline std::vector<uint8_t> PatchWaterLight(std::span<const uint8_t> code, const WaterShader& water) {
  constexpr uint32_t EXTENDED = 1u << 31;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  std::vector<std::array<size_t, 2>> sites;  // each sample's place and its operands'
  size_t temps_at = 0;
  for (size_t at = 2; at < tokens.size();) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    if (opcode == dxbc::OP_DCL_TEMPS) temps_at = at;
    if (opcode >= dxbc::OP_SAMPLE && opcode <= dxbc::OP_SAMPLE_B) {
      const size_t operands = dxbc::internal::FirstOperand(tokens, at);
      // Destination, address, resource, sampler: two tokens each (one immediate index).
      if (operands + 8 <= at + length && (tokens[operands + 4] & 0x001FF000) == 0x00107000 && tokens[operands + 5] == water.refraction_slot
          && std::popcount((tokens[operands] >> 4) & 0xFu) >= 3) {
        if ((tokens[operands] & 0x801FF00F) != 0x00100002 || (tokens[operands + 2] & EXTENDED) != 0 || (tokens[operands + 6] & 0x001FF000) != 0x00106000) return {};
        sites.push_back({at, operands});
      }
    }
    at += length;
  }
  if (temps_at == 0 || sites.empty()) return {};
  const uint32_t temp = tokens[temps_at + 1];
  // The last sample first: the earlier ones keep their places.
  for (auto site = sites.rbegin(); site != sites.rend(); ++site) {
    const auto [at, operands] = *site;
    const uint32_t colour = tokens[operands + 1];
    const std::array<uint32_t, 9> added = {dxbc::OP_MAD | (9u << 24), ((tokens[operands] & 0xF0) == 0xF0 ? (tokens[operands] & ~0x80u) : tokens[operands]),
                                           colour, 0x00100E46, colour, 0x00100E46, temp, 0x00100E46, colour};
    std::vector<uint32_t> light = {dxbc::OP_SAMPLE_L | (tokens[at] & EXTENDED) | (static_cast<uint32_t>(operands - at + 10) << 24)};
    light.insert(light.end(), tokens.begin() + static_cast<ptrdiff_t>(at + 1), tokens.begin() + static_cast<ptrdiff_t>(operands + 8));
    light[operands - at + 1] = temp;
    light[operands - at + 5] = WATER_CAUSTICS_SLOT;
    light.insert(light.end(), {dxbc::IMMEDIATE_SCALAR, 0u});
    tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(at + dxbc::Length(tokens, at)), added.begin(), added.end());
    tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(at), light.begin(), light.end());
  }
  DeclareCaustics(&tokens, temps_at);
  return dxbc::Write(code, program);
}

// The sampler of what the add-on lays over the game's wave normals (PatchWaterWaves): RTX Remix's for its water, linear, wrapping, 8 x
// anisotropic (rtx_options.h:1023), its mips biased by log2(drawn / shown) (rtx_scene_manager.cpp:336-360).
constexpr UINT WATER_SAMPLER_SLOT = 13;
inline D3D11_SAMPLER_DESC WaterSampler(float mip_bias) {
  return {.Filter = D3D11_FILTER_ANISOTROPIC, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
          .MipLODBias = mip_bias, .MaxAnisotropy = 8, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
}
// Waves Around Wading Units (wading_waves.hpp): their picture, slope x, slope z, weight, height, laid over the world every WADING_WINDOW metres.
constexpr UINT WADING_WAVES_SLOT = 53;
constexpr float WADING_WINDOW = 307.2f;

// Where a river's or a plane's shader makes its waves' sum a normal, four instructions that are there once and outside every branch:
//   add rN.m, rN, l(0, 1, 0, 0) / dp3 r, rN, rN / rsq r, r / mul rN.m, r, rN
struct WaveSum {
  size_t temps_at = 0;                // dcl_temps
  size_t behind = 0;                  // the mul's end
  uint32_t normal = 0;                // rN
  uint32_t normal_mask = 0;           // m
  std::vector<size_t> samples;        // the normal map's samples
  std::vector<uint32_t> extended;     // their extended tokens, none below shader model 5
  std::set<uint32_t> samplers;        // the slots the shader declares
  std::set<uint32_t> resources;
};
inline std::optional<WaveSum> FindWaveSum(const std::vector<uint32_t>& tokens, uint32_t normal_slot) {
  constexpr uint32_t UP = std::bit_cast<uint32_t>(1.f);
  WaveSum sum;
  int nesting = 0;
  int anchors = 0;
  for (size_t at = 2; at < tokens.size();) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return std::nullopt;
    if (opcode == dxbc::OP_DCL_TEMPS) sum.temps_at = at;
    if (opcode == dxbc::OP_DCL_SAMPLER) sum.samplers.insert(tokens[at + 2]);
    if (opcode == dxbc::OP_DCL_RESOURCE) sum.resources.insert(tokens[at + 2]);
    if (opcode == dxbc::OP_SAMPLE) {
      const size_t operands = dxbc::internal::FirstOperand(tokens, at);
      if (operands + 8 <= at + length && (tokens[operands + 4] & 0x001FF000) == 0x00107000 && tokens[operands + 5] == normal_slot) {
        sum.samples.push_back(at);
        sum.extended.assign(tokens.begin() + static_cast<ptrdiff_t>(at + 1), tokens.begin() + static_cast<ptrdiff_t>(operands));
      }
    }
    if (opcode == dxbc::OP_ENDIF || opcode == dxbc::OP_ENDLOOP || opcode == dxbc::OP_ENDSWITCH) --nesting;
    if (opcode == dxbc::OP_IF || opcode == dxbc::OP_LOOP || opcode == dxbc::OP_SWITCH) ++nesting;
    if (opcode == dxbc::OP_ADD) {
      constexpr std::array<uint32_t, 4> CHAIN = {dxbc::OP_ADD, dxbc::OP_DP3, dxbc::OP_RSQ, dxbc::OP_MUL};
      std::array<std::array<dxbc::Operand, 3>, 4> parts;
      size_t next = at;
      bool whole = true;
      for (size_t step = 0; step < CHAIN.size() && whole; ++step) {
        const size_t end = (next < tokens.size() ? next + dxbc::Length(tokens, next) : next);
        whole = next < end && end <= tokens.size() && (tokens[next] & 0x7FF) == CHAIN[step];
        if (!whole) break;
        size_t operand_at = dxbc::internal::FirstOperand(tokens, next);
        for (size_t index = 0; index < (step == 2 ? 2u : 3u) && whole; ++index) {
          const size_t taken = dxbc::ParseOperand(tokens, operand_at, end, &parts[step][index]);
          whole = taken != 0;
          operand_at += taken;
        }
        next = end;
      }
      if (whole) {
        const auto& [add, dot, root, scaled] = parts;
        const auto is_normal = [&](const dxbc::Operand& operand) { return operand.type == 0 && !operand.modified && operand.index[0] == add[0].index[0]; };
        const auto is_length = [&](const dxbc::Operand& operand) { return operand.type == 0 && operand.index[0] == dot[0].index[0]; };
        if (add[0].type == 0 && add[0].mode == 0 && std::popcount(add[0].select) == 3 && is_normal(add[1]) && add[2].type == dxbc::OPERAND_IMMEDIATE
            && add[2].values == std::array<uint32_t, 4>{0u, UP, 0u, 0u} && is_normal(dot[1]) && is_normal(dot[2]) && is_length(root[0]) && is_length(root[1])
            && is_normal(scaled[0]) && scaled[0].select == add[0].select && is_length(scaled[1]) && is_normal(scaled[2])) {
          ++anchors;
          if (nesting == 0) sum.behind = next;
          sum.normal = add[0].index[0];
          sum.normal_mask = add[0].select;
        }
      }
    }
    at += length;
  }
  if (sum.temps_at == 0 || anchors != 1 || sum.behind == 0) return std::nullopt;
  return sum;
}

// A river's or a plane's shader with the wading units' waves (empty: not as expected). Behind its waves' sum (FindWaveSum)
// the wave normal W is mixed in as RTX Remix does it (translucent_surface_material_interaction.slangh:184): normalize(n + weight x (W - up)).
// Where the picture has no slope or no weight, or none is bound, a movc keeps the game's n, its bits.
inline std::vector<uint8_t> PatchWaterWaves(std::span<const uint8_t> code, const WaterShader& water) {
  constexpr uint32_t UP = std::bit_cast<uint32_t>(1.f);
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  const std::optional<WaveSum> sum = FindWaveSum(tokens, water.normal_slot);
  if (!sum || sum->samplers.contains(WATER_SAMPLER_SLOT) || sum->resources.contains(WADING_WAVES_SLOT)) return {};
  const auto& [temps_at, behind, normal, normal_mask, samples, extended, samplers, resources] = *sum;
  // The normal's x, y and z in its register, and the wave's x, y and z in the lanes the normal has them.
  std::array<uint32_t, 3> lanes = {};
  uint32_t from_wave = 0;
  for (uint32_t lane = 0, axis = 0; lane < 4; ++lane) {
    if ((normal_mask & (1u << lane)) == 0) continue;
    lanes[axis] = lane;
    from_wave |= axis << (2 * lane);
    ++axis;
  }
  const uint32_t from_normal = lanes[0] | (lanes[1] << 2) | (lanes[2] << 4) | (lanes[0] << 6);
  const auto swizzled = [](uint32_t swizzle) { return 0x00100006 | (swizzle << 4); };
  const uint32_t waves = tokens[temps_at + 1];  // rT
  const uint32_t wave_normal = waves + 1;       // rU
  const uint32_t scale = std::bit_cast<uint32_t>(1.f / WADING_WINDOW);
  constexpr uint32_t NEGATED = 0x80000000;
  constexpr uint32_t NEGATE = 0x00000041;
  std::vector<uint32_t> added = {
      // mul rT.xy, vW.xzxx, l(1 / 307.2, 1 / 307.2, 0, 0)
      dxbc::OP_MUL | (10u << 24), 0x00100032, waves, 0x00101086, water.world_input, 0x00004002, scale, scale, 0u, 0u,
      // sample rT.xyzw, rT.xyxx, t53.xyzw, s13
      dxbc::OP_SAMPLE | (extended.empty() ? 0u : (1u << 31)) | (static_cast<uint32_t>(9 + extended.size()) << 24),
  };
  added.insert(added.end(), extended.begin(), extended.end());
  added.insert(added.end(), {
      0x001000F2, waves, 0x00100046, waves, 0x00107E46, WADING_WAVES_SLOT, 0x00106000, WATER_SAMPLER_SLOT,
      // rU = W - up, W = normalize(-slope x, 1, -slope z): dp2 rU.w, rT, rT / add rU.w, rU.w, l(1) / rsq rU.w, rU.w / mul rU.xz, -rT.xxyx, rU.wwww / add rU.y, rU.w, l(-1)
      dxbc::OP_DP2 | (7u << 24), 0x00100082, wave_normal, 0x00100046, waves, 0x00100046, waves,
      dxbc::OP_ADD | (7u << 24), 0x00100082, wave_normal, 0x0010003A, wave_normal, 0x00004001, UP,
      dxbc::OP_RSQ | (5u << 24), 0x00100082, wave_normal, 0x0010003A, wave_normal,
      dxbc::OP_MUL | (8u << 24), 0x00100052, wave_normal, NEGATED | 0x00100106, NEGATE, waves, 0x00100FF6, wave_normal,
      dxbc::OP_ADD | (7u << 24), 0x00100022, wave_normal, 0x0010003A, wave_normal, 0x00004001, std::bit_cast<uint32_t>(-1.f),
      // rU = normalize(n + weight x rU): mad rU.xyz, rT.zzzz, rU.xyzx, rN / dp3 rU.w, rU, rU / rsq rU.w, rU.w / mul rU.xyz, rU.wwww, rU.xyzx
      dxbc::OP_MAD | (9u << 24), 0x00100072, wave_normal, 0x00100AA6, waves, 0x00100246, wave_normal, swizzled(from_normal), normal,
      dxbc::OP_DP3 | (7u << 24), 0x00100082, wave_normal, 0x00100246, wave_normal, 0x00100246, wave_normal,
      dxbc::OP_RSQ | (5u << 24), 0x00100082, wave_normal, 0x0010003A, wave_normal,
      dxbc::OP_MUL | (7u << 24), 0x00100072, wave_normal, 0x00100FF6, wave_normal, 0x00100246, wave_normal,
      // Any wave here: mul rT.xy, rT.xyxx, rT.zzzz / ne rT.xy, rT.xyxx, l(0, 0, 0, 0) / or rT.x, rT.x, rT.y / movc rN.m, rT.xxxx, rU, rN
      dxbc::OP_MUL | (7u << 24), 0x00100032, waves, 0x00100046, waves, 0x00100AA6, waves,
      dxbc::OP_NE | (10u << 24), 0x00100032, waves, 0x00100046, waves, 0x00004002, 0u, 0u, 0u, 0u,
      dxbc::OP_OR | (7u << 24), 0x00100012, waves, 0x0010000A, waves, 0x0010001A, waves,
      dxbc::OP_MOVC | (9u << 24), 0x00100002 | (normal_mask << 4), normal, 0x00100006, waves, swizzled(from_wave), wave_normal, 0x00100E46, normal,
  });
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(behind), added.begin(), added.end());
  // dcl_sampler s13, mode_default / dcl_resource_texture2d (float,float,float,float) t53
  constexpr std::array<uint32_t, 7> DECLARATIONS = {dxbc::OP_DCL_SAMPLER | (3u << 24), 0x00106000, WATER_SAMPLER_SLOT,
                                                    dxbc::OP_DCL_RESOURCE | (3u << 11) | (4u << 24), 0x00107000, WADING_WAVES_SLOT, 0x5555};
  tokens[temps_at + 1] += 2;
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(temps_at), DECLARATIONS.begin(), DECLARATIONS.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, program);
}

// Far Water From Waves (R-2824, water_builds.hpp): the first two moments of the normal map's slopes, own mips of both
// (water_moments.cs_5_0.hlsl), and the river's mean normal and the spread of its waves in a pixel, water_lobe.hlsli's two words.
constexpr UINT WATER_SLOPES_SLOT = 61;
constexpr UINT WATER_SQUARES_SLOT = 62;
constexpr uint32_t WATER_LOBE_TARGET = 4;

// A river's or a plane's shader that also writes the mean and the spread of its waves, as NVIDIA WaveWorks takes them (OceanSurfacePS.hlsl; empty: not
// as expected). Of its own targets only the sun's highlight changes, on far water. Before each of the normal map's three samples, at that sample's own coordinates (2E9F5935 writes the
// result over them): the moments m and q there, faded to m x m where the map is magnified (:110-122, :227), summed with the shader's weights 1, 1, .3
// (CombineMoments, :196-202). Behind the waves' sum (FindWaveSum): divided by the sum's up part, at least 1e-5 wide (:500-501, :614), and packed.
// `waves`: a build PatchWaterWaves made; the wading units' waves bend the mean and bring no spread (:312, :321).
//
// The sun's highlight comes from all of those waves too, in WaveWorks' form (:427-448): the density of the slopes that mirror the sun to the eye, over
// 4 (seen area + the waves in each other's shade) H.y^4. What stands in her numbers' places keeps the game's look:
// - her smallest roughness: the widths of the game's two highlights as variances of the slope (added to the waves': Olano, Baker, "LEAN Mapping", 2010).
//   The game's highlights are round about the mirrored ray, not about the wave: across the sun's direction a ray turns by 2 V.H of the wave's angle, along
//   it by 2 (Xu and others, "Anisotropic Spherical Gaussians", 2013), so across it the variance is (2 / (V.y + L.y))^2 times that along it;
// - her sun's strength: the light the game's two highlights hold together, and the game's fresnel, colour and shadow, which come after this;
// - her V.y (1 + Lambda V): the seen area of the waves about their mean, as WaterAmount has it (Heitz, "Understanding the Masking-Shadowing Function in
//   Microfacet-Based BRDFs", 2014). Hers holds for waves that are level on the whole; a far pixel of a river is tilted.
// Near water keeps the game's one wave a pixel, by the share the game's own blur has there (rt_reflection_blur.hlsli RtRiverLight, .98: the game's
// g_min_normal_dot), and so do a sun at or under the horizon and a picture without HDR, whose highlight is another. The game asks whether the pixel's one
// wave looks at the sun; hers does not ask: the waves' light is there either way, the game's only where it was.
inline std::vector<uint8_t> PatchWaterWidths(std::span<const uint8_t> code, const WaterShader& water, bool waves) {
  namespace parts = dxbc::internal;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  const std::optional<WaveSum> sum = FindWaveSum(tokens, water.normal_slot);
  constexpr std::array<float, 3> WEIGHTS = {1.f, 1.f, 0.3f};
  if (!sum || sum->samples.size() != WEIGHTS.size() || sum->samples.back() >= sum->behind) return {};
  if (sum->samplers.contains(WATER_SAMPLER_SLOT) != waves || sum->resources.contains(WADING_WAVES_SLOT) != waves) return {};
  if (sum->resources.contains(WATER_SLOPES_SLOT) || sum->resources.contains(WATER_SQUARES_SLOT)) return {};
  // The game's two highlights, each once behind the sum: mad rN, rN, l(its .453991 or .809017), l(1), soon after it mul rD, |the highlight|, rN (either
  // order), one lane each.
  constexpr std::array<float, 2> FACING = {0.453991f, 0.809017f};  // how much of each hangs on the wave's N.L
  std::array<size_t, 2> highlights = {};                           // the muls
  std::array<int, 2> highlight_counts = {};
  std::array<uint32_t, 2> facing_temps = {};  // rN's register and lane while its mul is looked for
  std::array<int, 2> left = {};               // for so many instructions more
  struct Question {
    size_t at = 0, before = 0;  // an if, and the instruction before it
  };
  std::vector<Question> open;
  std::array<Question, 2> questions;  // the innermost around each highlight
  for (size_t at = 2, before = 0; at < tokens.size(); before = std::exchange(at, at + dxbc::Length(tokens, at))) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode == dxbc::OP_IF) open.push_back({.at = at, .before = before});
    if (opcode == dxbc::OP_ENDIF && !open.empty()) open.pop_back();
    if (opcode != dxbc::OP_MAD && opcode != dxbc::OP_MUL) {
      for (int& more : left) more = std::max(more - 1, 0);
      continue;
    }
    const size_t end = at + dxbc::Length(tokens, at);
    size_t next = parts::FirstOperand(tokens, at);
    std::array<dxbc::Operand, 4> operands;
    for (size_t index = 0; index < (opcode == dxbc::OP_MAD ? 4u : 3u); ++index) next += dxbc::ParseOperand(tokens, next, end, &operands.at(index));
    const auto& [destination, one, other, added_number] = operands;
    const bool one_lane = destination.type == parts::OPERAND_TEMP && std::popcount(destination.select) == 1;
    const uint32_t written = (destination.index[0] << 2) | static_cast<uint32_t>(std::countr_zero(destination.select | 0x8u));
    for (size_t index = 0; index < FACING.size(); ++index) {
      if (opcode == dxbc::OP_MAD) {
        const bool facing = one_lane && other.type == dxbc::OPERAND_IMMEDIATE && std::abs(std::bit_cast<float>(other.values[0]) - FACING.at(index)) < 1e-6f
                            && added_number.type == dxbc::OPERAND_IMMEDIATE && added_number.values[0] == std::bit_cast<uint32_t>(1.f);
        if (facing) {
          facing_temps.at(index) = written;
          left.at(index) = 10;
          continue;
        }
      } else if (left.at(index) != 0 && one_lane) {
        const auto reads = [&](const dxbc::Operand& operand) {
          return operand.type == parts::OPERAND_TEMP && !operand.modified && operand.mode == 2 && ((operand.index[0] << 2) | operand.select) == facing_temps.at(index);
        };
        const auto is_highlight = [](const dxbc::Operand& operand) { return operand.type == parts::OPERAND_TEMP && operand.modified && !operand.negated; };
        if ((reads(one) && is_highlight(other)) || (reads(other) && is_highlight(one))) {
          highlights.at(index) = at;
          questions.at(index) = open.empty() ? Question{} : open.back();
          ++highlight_counts.at(index);
          left.at(index) = 0;
          continue;
        }
      }
      left.at(index) = std::max(left.at(index) - 1, 0);
    }
  }
  if (highlight_counts != std::array<int, 2>{1, 1} || highlights[0] < sum->behind || highlights[1] < highlights[0]) return {};
  // Both stand under the same question, asked once right before the first: lt rQ.q, l(0), the one wave's N.L / if_nz rQ.q
  const size_t asked = questions[0].at;
  constexpr uint32_t IF_NOT_ZERO = dxbc::OP_IF | (1u << 18) | (3u << 24);
  if (asked < sum->behind || questions[1].at <= highlights[0] || tokens[asked] != IF_NOT_ZERO || tokens[questions[1].at] != IF_NOT_ZERO) return {};
  const uint32_t question = tokens[asked + 2];
  const uint32_t question_lane = (tokens[asked + 1] >> 4) & 3u;
  const size_t answer = parts::FirstOperand(tokens, questions[0].before);
  if (tokens[asked + 1] != parts::ComponentOperand(parts::OPERAND_TEMP, question_lane) || tokens[questions[1].at + 1] != tokens[asked + 1]
      || tokens[questions[1].at + 2] != question || (tokens[questions[0].before] & 0x7FF) != dxbc::OP_LT
      || tokens[answer] != parts::MaskedOperand(parts::OPERAND_TEMP, 1u << question_lane) || tokens[answer + 1] != question) {
    return {};
  }

  const size_t input_chunk = parts::FindChunk(code, program, "ISGN");
  const size_t output_chunk = parts::FindChunk(code, program, "OSGN");
  std::vector<parts::Element> inputs;
  std::vector<parts::Element> outputs;
  if (input_chunk == program.offsets.size() || output_chunk == program.offsets.size()) return {};
  if (!parts::ReadElements(code, program, input_chunk, &inputs) || !parts::ReadElements(code, program, output_chunk, &outputs)) return {};
  if (outputs.size() != WATER_LOBE_TARGET) return {};
  for (uint32_t target = 0; target < WATER_LOBE_TARGET; ++target) {
    if (!parts::Named(outputs[target], "sv_target") || outputs[target].reg != target) return {};
  }
  outputs.push_back({.name = outputs[0].name, .index = WATER_LOBE_TARGET, .system_value = outputs[0].system_value, .component_type = parts::TYPE_UINT,
                     .reg = WATER_LOBE_TARGET, .mask = 0x3, .rw_mask = 0xC});

  using Tokens = std::vector<uint32_t>;
  constexpr uint32_t SATURATE = 1u << 13;
  constexpr uint32_t OP_EXP = 25;
  constexpr uint32_t OP_LOG = 47;
  constexpr uint32_t OP_SQRT = 75;
  const uint32_t mean = tokens[sum->temps_at + 1];  // the sum of the normals' x, z and up parts
  const uint32_t spread = mean + 1;                 // of the slopes' variances x x, z z and x z
  const uint32_t first = mean + 2;
  const uint32_t second = mean + 3;
  const uint32_t sun = mean + 4;      // at last the game's share of its highlights, then the waves' light in each of the two
  const uint32_t scratch = mean + 5;
  const uint32_t derivative = ((tokens[0] >> 4) & 0xF) >= 5 ? dxbc::OP_DERIV_RTX_COARSE : dxbc::OP_DERIV_RTX;
  const uint32_t derivative_y = ((tokens[0] >> 4) & 0xF) >= 5 ? dxbc::OP_DERIV_RTY_COARSE : dxbc::OP_DERIV_RTY;
  // A temporary's parts by name ("xyxx"), `negated` or not; a number for every lane.
  const auto swizzle = [](std::string_view lanes) {
    uint32_t bits = 0;
    for (size_t lane = 0; lane < 4; ++lane) bits |= (lanes[lane] == 'w' ? 3u : static_cast<uint32_t>(lanes[lane] - 'x')) << (2 * lane);
    return bits << 4;
  };
  const auto temp = [&](uint32_t reg, std::string_view lanes, bool negated = false) -> Tokens {
    const uint32_t operand = 0x00100006 | swizzle(lanes);
    return negated ? Tokens{operand | 0x80000000u, 0x00000041u, reg} : Tokens{operand, reg};
  };
  const auto magnitude = [&](uint32_t reg, std::string_view lanes, bool negated = false) -> Tokens {
    return {0x80100006 | swizzle(lanes), (negated ? 0x000000C1u : 0x00000081u), reg};
  };
  const auto to_sun = [&](std::string_view lanes) -> Tokens { return {0x80208006 | swizzle(lanes), 0x00000041u, water.lighting_slot, 0}; };  // -sun_direction: c0.yzw
  const auto numbers = [](float x, float y, float z, float w) -> Tokens {
    return {0x00004002, std::bit_cast<uint32_t>(x), std::bit_cast<uint32_t>(y), std::bit_cast<uint32_t>(z), std::bit_cast<uint32_t>(w)};
  };
  const auto number = [](float value) -> Tokens { return {dxbc::IMMEDIATE_SCALAR, std::bit_cast<uint32_t>(value)}; };
  const auto into = [](uint32_t reg, uint32_t mask) -> Tokens { return {parts::MaskedOperand(parts::OPERAND_TEMP, mask), reg}; };
  constexpr uint32_t X = 0x1;
  constexpr uint32_t Y = 0x2;
  constexpr uint32_t Z = 0x4;
  constexpr uint32_t W = 0x8;
  Tokens added;
  // `extended`: the normal map's own sample's tokens (a 2D texture of floats), as every read of a texture takes them in shader model 5.
  const auto emit = [&added](uint32_t opcode, std::initializer_list<Tokens> operands, const Tokens& extended = {}) {
    const size_t at = added.size();
    added.push_back(opcode | (extended.empty() ? 0u : (1u << 31)));
    added.insert(added.end(), extended.begin(), extended.end());
    for (const Tokens& operand : operands) added.insert(added.end(), operand.begin(), operand.end());
    added[at] |= static_cast<uint32_t>(added.size() - at) << 24;
  };
  const auto texture = [](uint32_t slot) -> Tokens { return {0x00107E46, slot}; };
  const Tokens sampler = {0x00106000, WATER_SAMPLER_SLOT};
  const Tokens& extended = sum->extended;

  // Behind the sum first: what stands before it keeps its place.
  emit(dxbc::OP_ADD, {into(mean, Z), temp(mean, "zzzz"), number(1.f)});
  emit(dxbc::OP_DIV, {into(first, X | Y), temp(mean, "xyxx"), temp(mean, "zzzz")});  // the mean's tilt
  emit(dxbc::OP_MUL, {into(mean, W), temp(mean, "zzzz"), temp(mean, "zzzz")});
  emit(dxbc::OP_DIV, {into(spread, X | Y | Z), temp(spread, "xyzx"), temp(mean, "wwww")});
  emit(dxbc::OP_MAX, {into(spread, X | Y), temp(spread, "xyxx"), number(0.f)});
  emit(dxbc::OP_ADD, {into(spread, X | Y), temp(spread, "xyxx"), number(1e-5f)});
  // mean = normalize(tilt.x, 1, tilt.y)
  emit(dxbc::OP_DP2, {into(first, Z), temp(first, "xyxx"), temp(first, "xyxx")});
  emit(dxbc::OP_ADD, {into(first, Z), temp(first, "zzzz"), number(1.f)});
  emit(dxbc::OP_RSQ, {into(first, Z), temp(first, "zzzz")});
  emit(dxbc::OP_MUL, {into(mean, X | Z), temp(first, "xxyx"), temp(first, "zzzz")});
  emit(dxbc::OP_MOV, {into(mean, Y), temp(first, "zzzz")});
  if (waves) {
    // mean = normalize(mean + weight x (W - up)), W = normalize(-slope x, 1, -slope z), as PatchWaterWaves
    emit(dxbc::OP_MUL, {into(first, X | Y), {0x00101086, water.world_input}, number(1.f / WADING_WINDOW)});
    emit(dxbc::OP_SAMPLE, {into(first, X | Y | Z | W), temp(first, "xyxx"), texture(WADING_WAVES_SLOT), sampler}, extended);
    emit(dxbc::OP_DP2, {into(second, W), temp(first, "xyxx"), temp(first, "xyxx")});
    emit(dxbc::OP_ADD, {into(second, W), temp(second, "wwww"), number(1.f)});
    emit(dxbc::OP_RSQ, {into(second, W), temp(second, "wwww")});
    emit(dxbc::OP_MUL, {into(second, X | Z), temp(first, "xxyx", true), temp(second, "wwww")});
    emit(dxbc::OP_ADD, {into(second, Y), temp(second, "wwww"), number(-1.f)});
    emit(dxbc::OP_MAD, {into(mean, X | Y | Z), temp(first, "zzzz"), temp(second, "xyzx"), temp(mean, "xyzx")});
    emit(dxbc::OP_DP3, {into(mean, W), temp(mean, "xyzx"), temp(mean, "xyzx")});
    emit(dxbc::OP_RSQ, {into(mean, W), temp(mean, "wwww")});
    emit(dxbc::OP_MUL, {into(mean, X | Y | Z), temp(mean, "wwww"), temp(mean, "xyzx")});
  }
  // spread = sx, sz, r = clamp(xz / max(sx sz, 1e-6), -.999, .999)
  emit(OP_SQRT, {into(spread, X | Y), temp(spread, "xyxx")});
  emit(dxbc::OP_MUL, {into(spread, W), temp(spread, "xxxx"), temp(spread, "yyyy")});
  emit(dxbc::OP_MAX, {into(spread, W), temp(spread, "wwww"), number(1e-6f)});
  emit(dxbc::OP_DIV, {into(spread, Z), temp(spread, "zzzz"), temp(spread, "wwww")});
  emit(dxbc::OP_MAX, {into(spread, Z), temp(spread, "zzzz"), number(-0.999f)});
  emit(dxbc::OP_MIN, {into(spread, Z), temp(spread, "zzzz"), number(0.999f)});

  // The sun. The game's two highlights: the light each holds over all directions (its curve's integral) and its width as a variance of the slope, out of
  // the shader's own constants (tw_far_water works them out again).
  constexpr std::array<float, 2> HELD = {6.1766e-4f, 1.86273e-3f};
  constexpr std::array<float, 2> WIDTHS = {4.9489e-5f, 4.52425e-4f};
  constexpr float HALF_IN_BITS = -0.72134752f;  // exp(-x / 2) = 2^(this x)
  // first = (m.x, 1, m.y), m the mean slope
  emit(dxbc::OP_MAX, {into(spread, W), temp(mean, "yyyy"), number(1e-4f)});
  emit(dxbc::OP_DIV, {into(first, X | Y | Z), temp(mean, "xyzx"), temp(spread, "wwww")});
  // scratch = V to the eye (camera_VS_PS c0.xyz, b0 in all five), second = H between V and L to the sun; second.w = H.L
  emit(dxbc::OP_ADD, {into(scratch, X | Y | Z), {0x00208246, 0u, 0u}, {0x80101246, 0x00000041, water.world_input}});
  emit(dxbc::OP_DP3, {into(scratch, W), temp(scratch, "xyzx"), temp(scratch, "xyzx")});
  emit(dxbc::OP_RSQ, {into(scratch, W), temp(scratch, "wwww")});
  emit(dxbc::OP_MUL, {into(scratch, X | Y | Z), temp(scratch, "xyzx"), temp(scratch, "wwww")});
  emit(dxbc::OP_ADD, {into(second, X | Y | Z), temp(scratch, "xyzx"), to_sun("yzwy")});
  // mean.w = k = ((2 / (V.y + L.y))^2 - 1) / |L.xz|^2: how much wider the highlights are across the sun's direction, (L.z, -L.x) in the level plane
  emit(dxbc::OP_MUL, {into(mean, W), temp(second, "yyyy"), temp(second, "yyyy")});
  emit(dxbc::OP_DIV, {into(mean, W), number(4.f), temp(mean, "wwww")});
  emit(dxbc::OP_ADD, {into(mean, W), temp(mean, "wwww"), number(-1.f)});
  emit(dxbc::OP_DP2, {into(spread, W), to_sun("ywyy"), to_sun("ywyy")});
  emit(dxbc::OP_MAX, {into(spread, W), temp(spread, "wwww"), number(1e-4f)});
  emit(dxbc::OP_DIV, {into(mean, W), temp(mean, "wwww"), temp(spread, "wwww")});
  emit(dxbc::OP_DP3, {into(second, W), temp(second, "xyzx"), temp(second, "xyzx")});
  emit(dxbc::OP_RSQ, {into(second, W), temp(second, "wwww")});
  emit(dxbc::OP_MUL, {into(second, X | Y | Z), temp(second, "xyzx"), temp(second, "wwww")});
  emit(dxbc::OP_DP3, {into(second, W), temp(second, "xyzx"), to_sun("yzwy")});
  emit(dxbc::OP_MAX, {into(second, Y), temp(second, "yyyy"), number(1e-4f)});
  // sun.xy = V and L against the mean, u = D.y + D.xz.m; second.xz = d, the slope that mirrors the sun less m; spread.w = V.y / L.y
  emit(dxbc::OP_DP3, {into(sun, X), temp(scratch, "xyzx"), temp(first, "xyzx")});
  emit(dxbc::OP_DP3, {into(sun, Y), to_sun("yzwy"), temp(first, "xyzx")});
  emit(dxbc::OP_DIV, {into(second, X | Z), temp(second, "xxzx"), temp(second, "yyyy")});
  emit(dxbc::OP_ADD, {into(second, X | Z), temp(second, "xxzx"), temp(first, "xxzx", true)});
  emit(dxbc::OP_DIV, {into(spread, W), temp(scratch, "yyyy"), to_sun("zzzz")});
  // first = the slopes' variances xx and zz, and xz; sun.zw = s, the deviation of u from wave to wave, along V and along L
  emit(dxbc::OP_MUL, {into(first, X | Y | Z), temp(spread, "xyxx"), temp(spread, "xyyx")});
  emit(dxbc::OP_MUL, {into(first, Z), temp(first, "zzzz"), temp(spread, "zzzz")});
  emit(dxbc::OP_MUL, {into(scratch, X | Y | Z), temp(scratch, "xzxx"), temp(scratch, "xzzx")});
  emit(dxbc::OP_DP4, {into(sun, Z), temp(scratch, "xyzz"), temp(first, "xyzz")});
  emit(dxbc::OP_MUL, {into(scratch, X | Y | Z), to_sun("ywyy"), to_sun("ywwy")});
  emit(dxbc::OP_DP4, {into(sun, W), temp(scratch, "xyzz"), temp(first, "xyzz")});
  emit(dxbc::OP_MAX, {into(sun, Z | W), temp(sun, "zzzw"), number(1e-10f)});
  emit(OP_SQRT, {into(sun, Z | W), temp(sun, "zzzw")});
  // The mean of max(u, 0) over the waves is s (max(q, 0) + R), q = u / s, R = phi(q) - |q| Q(|q|), phi and Q the normal density and its tail (Q by
  // Abramowitz, Stegun 7.1.26); that of max(-u, 0) has max(-q, 0). scratch.z = the area seen from V, scratch.w = what lies in shade seen from L
  emit(dxbc::OP_DIV, {into(sun, X | Y), temp(sun, "xyxx"), temp(sun, "zwzz")});
  emit(dxbc::OP_MAD, {into(scratch, X | Y), magnitude(sun, "xyxx"), number(0.23164189f), number(1.f)});
  emit(dxbc::OP_DIV, {into(scratch, X | Y), number(1.f), temp(scratch, "xyxx")});
  emit(dxbc::OP_MAD, {into(scratch, Z | W), temp(scratch, "xxxy"), number(0.530702715f), number(-0.726576014f)});
  emit(dxbc::OP_MAD, {into(scratch, Z | W), temp(scratch, "zzzw"), temp(scratch, "xxxy"), number(0.710706871f)});
  emit(dxbc::OP_MAD, {into(scratch, Z | W), temp(scratch, "zzzw"), temp(scratch, "xxxy"), number(-0.142248368f)});
  emit(dxbc::OP_MAD, {into(scratch, Z | W), temp(scratch, "zzzw"), temp(scratch, "xxxy"), number(0.127414796f)});
  emit(dxbc::OP_MUL, {into(scratch, Z | W), temp(scratch, "zzzw"), temp(scratch, "xxxy")});
  emit(dxbc::OP_MAD, {into(scratch, Z | W), magnitude(sun, "xxxy", true), temp(scratch, "zzzw"), number(0.39894228f)});
  emit(dxbc::OP_MUL, {into(scratch, X | Y), temp(sun, "xyxx"), temp(sun, "xyxx")});
  emit(dxbc::OP_MUL, {into(scratch, X | Y), temp(scratch, "xyxx"), number(HALF_IN_BITS)});
  emit(OP_EXP, {into(scratch, X | Y), temp(scratch, "xyxx")});
  emit(dxbc::OP_MAX, {into(sun, X), temp(sun, "xxxx"), number(0.f)});
  emit(dxbc::OP_MAX, {into(sun, Y), temp(sun, "yyyy", true), number(0.f)});
  emit(dxbc::OP_MAD, {into(scratch, Z | W), temp(scratch, "zzzw"), temp(scratch, "xxxy"), temp(sun, "xxxy")});
  emit(dxbc::OP_MUL, {into(scratch, Z | W), temp(scratch, "zzzw"), temp(sun, "zzzw")});
  // scratch.z = 2 pi 4 (seen area + V.y / L.y x shade) H.y^4
  emit(dxbc::OP_MAX, {into(scratch, W), temp(scratch, "wwww"), number(0.f)});
  emit(dxbc::OP_MAD, {into(scratch, Z), temp(scratch, "wwww"), temp(spread, "wwww"), temp(scratch, "zzzz")});
  emit(dxbc::OP_MAX, {into(scratch, Z), temp(scratch, "zzzz"), number(1e-6f)});
  emit(dxbc::OP_MUL, {into(scratch, W), temp(second, "yyyy"), temp(second, "yyyy")});
  emit(dxbc::OP_MUL, {into(scratch, W), temp(scratch, "wwww"), temp(scratch, "wwww")});
  emit(dxbc::OP_MUL, {into(scratch, Z), temp(scratch, "zzzz"), temp(scratch, "wwww")});
  emit(dxbc::OP_MUL, {into(scratch, Z), temp(scratch, "zzzz"), number(25.1327412f)});
  // With each highlight's width w and k = mean.w: a = xx + w (1 + k L.z L.z) in sun.xy, b = zz + w (1 + k L.x L.x) in sun.zw, c = xz - w k L.x L.z in
  // first.zw, the determinant a b - c c in first.xy; then in sun.xy
  // its light x exp(-(d.x d.x b + d.y d.y a - 2 d.x d.y c) / (2 determinant)) / (sqrt(determinant) scratch.z) x the game's facing at H
  emit(dxbc::OP_MUL, {into(scratch, X | Y | W), to_sun("wyyy"), to_sun("wyyw")});
  emit(dxbc::OP_MUL, {into(scratch, X | Y | W), temp(scratch, "xyxw"), temp(mean, "wwww")});
  emit(dxbc::OP_ADD, {into(scratch, X | Y), temp(scratch, "xyxx"), number(1.f)});
  emit(dxbc::OP_MAD, {into(sun, X | Y | Z | W), temp(scratch, "xxyy"), numbers(WIDTHS[0], WIDTHS[1], WIDTHS[0], WIDTHS[1]), temp(first, "xxyy")});
  emit(dxbc::OP_MAD, {into(first, Z | W), temp(scratch, "wwww"), numbers(0.f, 0.f, -WIDTHS[0], -WIDTHS[1]), temp(first, "zzzz")});
  emit(dxbc::OP_MUL, {into(first, X | Y), temp(first, "zwzz"), temp(first, "zwzz")});
  emit(dxbc::OP_MAD, {into(first, X | Y), temp(sun, "xyxx"), temp(sun, "zwzz"), temp(first, "xyxx", true)});
  emit(dxbc::OP_MUL, {into(scratch, X | Y | W), temp(second, "xzxx"), temp(second, "xzzz")});
  emit(dxbc::OP_MUL, {into(sun, X | Y), temp(sun, "xyxx"), temp(scratch, "yyyy")});
  emit(dxbc::OP_MAD, {into(sun, X | Y), temp(sun, "zwzz"), temp(scratch, "xxxx"), temp(sun, "xyxx")});
  emit(dxbc::OP_MUL, {into(scratch, X | Y), temp(scratch, "wwww"), temp(first, "zwzz")});
  emit(dxbc::OP_MAD, {into(sun, X | Y), temp(scratch, "xyxx"), number(-2.f), temp(sun, "xyxx")});
  emit(dxbc::OP_DIV, {into(sun, X | Y), temp(sun, "xyxx"), temp(first, "xyxx")});
  emit(dxbc::OP_MUL, {into(sun, X | Y), temp(sun, "xyxx"), number(HALF_IN_BITS)});
  emit(OP_EXP, {into(sun, X | Y), temp(sun, "xyxx")});
  emit(OP_SQRT, {into(first, X | Y), temp(first, "xyxx")});
  emit(dxbc::OP_MUL, {into(first, X | Y), temp(first, "xyxx"), temp(scratch, "zzzz")});
  emit(dxbc::OP_DIV, {into(sun, X | Y), temp(sun, "xyxx"), temp(first, "xyxx")});
  emit(dxbc::OP_MUL, {into(sun, X | Y), temp(sun, "xyxx"), numbers(HELD[0], HELD[1], 0.f, 0.f)});
  emit(dxbc::OP_ADD, {into(first, X), temp(second, "wwww"), number(-1.f)});
  emit(dxbc::OP_MAD, {into(first, X | Y), temp(first, "xxxx"), numbers(FACING[0], FACING[1], 0.f, 0.f), number(1.f)});
  emit(dxbc::OP_MUL, {into(sun, X | Y), temp(sun, "xyxx"), temp(first, "xyxx")});
  // The game's share, smoothstep(.98, 1, 1 - |spread|^2); the waves' two lights x the rest move on to y and z
  emit(dxbc::OP_DP2, {into(first, Z), temp(spread, "xyxx"), temp(spread, "xyxx")});
  emit(dxbc::OP_MAD | SATURATE, {into(first, Z), temp(first, "zzzz"), number(-50.f), number(1.f)});
  emit(dxbc::OP_MAD, {into(first, W), temp(first, "zzzz"), number(-2.f), number(3.f)});
  emit(dxbc::OP_MUL, {into(first, Z), temp(first, "zzzz"), temp(first, "zzzz")});
  emit(dxbc::OP_MUL, {into(first, Z), temp(first, "zzzz"), temp(first, "wwww")});
  emit(dxbc::OP_ADD, {into(first, W), temp(first, "zzzz", true), number(1.f)});
  emit(dxbc::OP_MUL, {into(sun, Y | Z), temp(sun, "xxyx"), temp(first, "wwww")});
  // Without a sun over the horizon or without HDR (g_hdr_on, c11.x) all of the game's: 1, 0, 0
  emit(dxbc::OP_LT, {into(first, X), number(0.f), to_sun("zzzz")});
  emit(dxbc::OP_LT, {into(first, Y), number(0.f), {0x0020800A, water.lighting_slot, 11u}});
  emit(dxbc::OP_AND, {into(first, X), temp(first, "xxxx"), temp(first, "yyyy")});
  emit(dxbc::OP_MOVC, {into(sun, X), temp(first, "xxxx"), temp(first, "zzzz"), number(1.f)});
  emit(dxbc::OP_AND, {into(sun, Y | Z), temp(sun, "xyzx"), temp(first, "xxxx")});

  // o4.x = ftou(mean.x 32767 + 32768.5) | ftou(mean.z 32767 + 32768.5) << 16: never 0
  const auto target = [](uint32_t mask) -> Tokens { return {parts::MaskedOperand(parts::OPERAND_OUTPUT, mask), WATER_LOBE_TARGET}; };
  const auto shift = [](uint32_t bits) -> Tokens { return {dxbc::IMMEDIATE_SCALAR, bits}; };
  emit(dxbc::OP_MAD, {into(mean, X | Z), temp(mean, "xxzx"), number(32767.f), number(32768.5f)});
  emit(dxbc::OP_FTOU, {into(mean, X | Z), temp(mean, "xxzx")});
  emit(dxbc::OP_ISHL, {into(mean, Z), temp(mean, "zzzz"), shift(16)});
  emit(dxbc::OP_OR, {target(X), temp(mean, "xxxx"), temp(mean, "zzzz")});
  // o4.y = sx in 11 bits, r sz in 11 bits, sqrt(1 - r r) sz in 10 bits, .5 at most
  emit(dxbc::OP_MAD, {into(first, X), temp(spread, "xxxx"), number(4094.f), number(0.5f)});
  emit(dxbc::OP_MIN, {into(first, X), temp(first, "xxxx"), number(2047.f)});
  emit(dxbc::OP_MUL, {into(first, Y), temp(spread, "zzzz"), temp(spread, "yyyy")});
  emit(dxbc::OP_MAD, {into(first, Y), temp(first, "yyyy"), number(2046.f), number(1024.5f)});
  emit(dxbc::OP_MAX, {into(first, Y), temp(first, "yyyy"), number(0.f)});
  emit(dxbc::OP_MIN, {into(first, Y), temp(first, "yyyy"), number(2047.f)});
  emit(dxbc::OP_MAD, {into(first, Z), temp(spread, "zzzz", true), temp(spread, "zzzz"), number(1.f)});
  emit(OP_SQRT, {into(first, Z), temp(first, "zzzz")});
  emit(dxbc::OP_MUL, {into(first, Z), temp(first, "zzzz"), temp(spread, "yyyy")});
  emit(dxbc::OP_MAD, {into(first, Z), temp(first, "zzzz"), number(2046.f), number(0.5f)});
  emit(dxbc::OP_MIN, {into(first, Z), temp(first, "zzzz"), number(1023.f)});
  emit(dxbc::OP_FTOU, {into(first, X | Y | Z), temp(first, "xyzx")});
  emit(dxbc::OP_ISHL, {into(first, Y), temp(first, "yyyy"), shift(11)});
  emit(dxbc::OP_ISHL, {into(first, Z), temp(first, "zzzz"), shift(22)});
  emit(dxbc::OP_OR, {into(first, X), temp(first, "xxxx"), temp(first, "yyyy")});
  emit(dxbc::OP_OR, {target(Y), temp(first, "xxxx"), temp(first, "zzzz")});
  // Behind each highlight's mul, the later one first: mad rD, rD, the game's share, the waves' light
  for (size_t index = highlights.size(); index-- > 0;) {
    const size_t at = highlights.at(index);
    const size_t operand = parts::FirstOperand(tokens, at);
    const uint32_t destination = tokens[operand];
    const uint32_t reg = tokens[operand + 1];
    const uint32_t lane = static_cast<uint32_t>(std::countr_zero((destination >> 4) & 0xFu));
    const std::array<uint32_t, 9> mixed = {dxbc::OP_MAD | (9u << 24), destination, reg, parts::ComponentOperand(parts::OPERAND_TEMP, lane), reg,
                                           parts::ComponentOperand(parts::OPERAND_TEMP, 0), sun, parts::ComponentOperand(parts::OPERAND_TEMP, static_cast<uint32_t>(index) + 1), sun};
    tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(at + dxbc::Length(tokens, at)), mixed.begin(), mixed.end());
  }
  // Before the question. Where the one wave looks away: none of the game's highlights; and the block runs there too when the waves have light (the wider
  // highlight's is over 0 wherever the other's is): and rS.x, rS.x, rQ.q / or rQ.q, rQ.q, rS.z
  const std::array<uint32_t, 14> either = {
      dxbc::OP_AND | (7u << 24), parts::MaskedOperand(parts::OPERAND_TEMP, X), sun, parts::ComponentOperand(parts::OPERAND_TEMP, 0), sun, tokens[asked + 1], question,
      dxbc::OP_OR | (7u << 24), parts::MaskedOperand(parts::OPERAND_TEMP, 1u << question_lane), question, tokens[asked + 1], question,
      parts::ComponentOperand(parts::OPERAND_TEMP, 2), sun};
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(asked), either.begin(), either.end());
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(sum->behind), added.begin(), added.end());

  // The samples, the last one first.
  for (size_t index = WEIGHTS.size(); index-- > 0;) {
    const size_t at = sum->samples[index];
    const size_t operands = parts::FirstOperand(tokens, at);
    const Tokens place(tokens.begin() + static_cast<ptrdiff_t>(operands + 2), tokens.begin() + static_cast<ptrdiff_t>(operands + 4));
    const float weight = WEIGHTS.at(index);
    added.clear();
    if (index == 0) {
      emit(dxbc::OP_MOV, {into(mean, X | Y | Z), number(0.f)});
      emit(dxbc::OP_MOV, {into(spread, X | Y | Z), number(0.f)});
    }
    // second.w = saturate(.25 x .5 x log2(the longer side of a pixel in texels, squared))
    emit(dxbc::OP_RESINFO, {into(first, X | Y), number(0.f), texture(WATER_SLOPES_SLOT)}, extended);
    emit(dxbc::OP_MUL, {into(first, X | Y), place, temp(first, "xyxx")});
    emit(derivative, {into(second, X | Y), temp(first, "xyxx")});
    emit(derivative_y, {into(second, Z | W), temp(first, "xxxy")});
    emit(dxbc::OP_DP2, {into(second, X), temp(second, "xyxx"), temp(second, "xyxx")});
    emit(dxbc::OP_DP2, {into(second, Y), temp(second, "zwzz"), temp(second, "zwzz")});
    emit(dxbc::OP_MAX, {into(second, X), temp(second, "xxxx"), temp(second, "yyyy")});
    emit(OP_LOG, {into(second, X), temp(second, "xxxx")});
    emit(dxbc::OP_MUL | SATURATE, {into(second, W), temp(second, "xxxx"), number(0.125f)});
    emit(dxbc::OP_SAMPLE, {into(first, X | Y | Z | W), place, texture(WATER_SLOPES_SLOT), sampler}, extended);
    emit(dxbc::OP_SAMPLE, {into(second, X | Y | Z), place, texture(WATER_SQUARES_SLOT), sampler}, extended);
    // mean += w (m, sqrt(1 - m m)); spread += w w fade (q - (m.x m.x, m.y m.y, m.x m.y))
    emit(dxbc::OP_DP2, {into(first, Z), temp(first, "xyxx"), temp(first, "xyxx")});
    emit(dxbc::OP_ADD | SATURATE, {into(first, Z), temp(first, "zzzz", true), number(1.f)});
    emit(OP_SQRT, {into(first, Z), temp(first, "zzzz")});
    emit(dxbc::OP_MAD, {into(mean, X | Y | Z), temp(first, "xyzx"), number(weight), temp(mean, "xyzx")});
    emit(dxbc::OP_MUL, {into(first, X | Y | Z), temp(first, "xyxx"), temp(first, "xyyx")});
    emit(dxbc::OP_ADD, {into(first, X | Y | Z), temp(second, "xyzx"), temp(first, "xyzx", true)});
    emit(dxbc::OP_MUL, {into(first, X | Y | Z), temp(first, "xyzx"), temp(second, "wwww")});
    emit(dxbc::OP_MAD, {into(spread, X | Y | Z), temp(first, "xyzx"), number(weight * weight), temp(spread, "xyzx")});
    tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(at), added.begin(), added.end());
  }

  // dcl_sampler s13, mode_default (a build with waves has it) / dcl_resource_texture2d (float,float,float,float) t61, t62 / dcl_output o4.xy
  Tokens declarations;
  if (!waves) declarations.insert(declarations.end(), {dxbc::OP_DCL_SAMPLER | (3u << 24), 0x00106000, WATER_SAMPLER_SLOT});
  for (const uint32_t slot : {WATER_SLOPES_SLOT, WATER_SQUARES_SLOT}) {
    declarations.insert(declarations.end(), {dxbc::OP_DCL_RESOURCE | (3u << 11) | (4u << 24), 0x00107000, slot, 0x5555});
  }
  declarations.insert(declarations.end(), {dxbc::OP_DCL_OUTPUT | (3u << 24), parts::MaskedOperand(parts::OPERAND_OUTPUT, X | Y), WATER_LOBE_TARGET});
  tokens[sum->temps_at + 1] += 6;
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(sum->temps_at), declarations.begin(), declarations.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return parts::ReplaceChunks(code, program, input_chunk, output_chunk, inputs, outputs);
}

// Where a water shader (`bend`: RIVER or SEA) begins to bend the picture of the bed by its wave's normal, that normal there (a plain
// temporary: two tokens; its xz in the first two of its swizzle) and its one write of o1, the water's albedo.
struct WaveBend {
  size_t temps_at = 0;
  size_t at = 0;
  size_t normal_at = 0;
  size_t colour_at = 0;
};

// None: not as expected. `colour`: with that write of o1 (gone from a shader PatchWaveNormal made).
inline std::optional<WaveBend> FindWaveBend(const std::vector<uint32_t>& tokens, Bend bend, bool colour = true) {
  constexpr uint32_t COLOUR = 0x001020F2;  // o1.xyzw
  // The game's compiler rounds 1 / 120 the other way: not by its bits.
  const auto is_scale = [&](uint32_t value) { return std::abs(std::bit_cast<float>(value) - (bend == Bend::RIVER ? 1.f / 120.f : 0.02f)) < 1e-6f; };
  const uint32_t bend_opcode = (bend == Bend::RIVER ? dxbc::OP_MAD : dxbc::OP_MUL);
  WaveBend found;
  int bends = 0;
  int colours = 0;
  int nesting = 0;
  std::array<size_t, 3> before = {};  // the three instructions before
  const auto is_mul = [&](size_t instruction) { return instruction != 0 && (tokens[instruction] & 0x7FF) == dxbc::OP_MUL; };
  for (size_t at = 2; at < tokens.size();) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    if (opcode == dxbc::OP_DCL_TEMPS) found.temps_at = at;
    if (opcode == dxbc::OP_ENDIF || opcode == dxbc::OP_ENDLOOP || opcode == dxbc::OP_ENDSWITCH) --nesting;
    if (opcode == dxbc::OP_MOV && length == 8 && tokens[at + 1] == COLOUR && tokens[at + 2] == 1) {
      ++colours;
      if (nesting == 0 && tokens[at + 4] == 0 && tokens[at + 5] == 0 && tokens[at + 6] == 0) found.colour_at = at;
    }
    if (opcode == bend_opcode) {
      dxbc::Operand operand;
      for (size_t next = dxbc::internal::FirstOperand(tokens, at); next < at + length; next += operand.length) {
        if (dxbc::ParseOperand(tokens, next, at + length, &operand) == 0) return {};
        if (operand.type != dxbc::OPERAND_IMMEDIATE || std::ranges::count_if(operand.values, is_scale) != 2 || std::ranges::count(operand.values, 0u) != 2) continue;
        ++bends;
        // Rivers: mul rW (normal x alpha), mul rW (x min(4 h, 1)), mad. The render scale's patch puts one more between them and the
        // mad, x the draw's share, into a temporary of its own (view_share.hpp): not one of the two.
        const auto written = [&](size_t instruction) { return tokens[dxbc::internal::FirstOperand(tokens, instruction) + 1]; };
        const bool scaled = is_mul(before[1]) && is_mul(before[2]) && written(before[1]) != written(before[2]);
        const size_t first = before[scaled ? 0 : 1];
        const bool expected = nesting == 0 && (bend == Bend::SEA || (is_mul(first) && is_mul(before[scaled ? 1 : 2])));
        if (expected) found.at = (bend == Bend::SEA ? at : first);
      }
    }
    if (opcode == dxbc::OP_IF || opcode == dxbc::OP_LOOP || opcode == dxbc::OP_SWITCH) ++nesting;
    before = {before[1], before[2], at};
    at += length;
  }
  if (found.temps_at == 0 || bends != 1 || found.at == 0 || (colour && (colours != 1 || found.colour_at < found.at))) return {};
  const size_t end = found.at + dxbc::Length(tokens, found.at);
  const size_t destination = dxbc::internal::FirstOperand(tokens, found.at);
  dxbc::Operand operand;
  found.normal_at = destination + dxbc::ParseOperand(tokens, destination, end, &operand);
  if (dxbc::ParseOperand(tokens, found.normal_at, end, &operand) != 2 || operand.type != 0 || operand.mode != 1 || operand.modified) return {};
  return found;
}

// Flatter Waves (water_builds.hpp): a river's or a plane's shader whose wave normal is NVIDIA's at low views, and which writes that normal as
// water_lobe.hlsli's two words with no spread (empty: not as expected). Behind the waves' sum (FindWaveSum), G the level water and V to the eye:
//   G.V >= .4: the game's n, its bits; else n = normalize(lerp(G, n, max(0, G.V) / .4))
// [NV: Godot fork 49a825d shaders/raytracing/brdf_inc.glsl:1005 clampShadingNormal, its threshold :196, on by default :187]. Everything of the
// shader that reflects takes it: the mirrored ray, the amount, the sun, the G-buffer's normal (:1002-1004: one normal for sampling, evaluation, direct
// light and the denoiser's inputs). The bed's picture is bent by the game's n as before (hers does not refract, scene_raytracing_raygen.glsl:551), and
// so is the wave normal PatchWaveNormal writes for the bed's guides. With PatchWaterWaves: this first, its mix goes in at the same place, before it.
inline std::vector<uint8_t> PatchFlatWaves(std::span<const uint8_t> code, const WaterShader& water) {
  namespace parts = dxbc::internal;
  constexpr float THRESHOLD = 0.4f;
  constexpr uint32_t LEVEL_WATER = 1024u << 11;  // the second word: no spread (its middle part is stored + 1024)
  constexpr uint32_t X = 0x1;
  constexpr uint32_t Y = 0x2;
  constexpr uint32_t XY = 0x3;
  constexpr uint32_t XYZ = 0x7;
  constexpr uint32_t W = 0x8;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  const auto sum = FindWaveSum(tokens, water.normal_slot);
  const auto bend = FindWaveBend(tokens, water.bend, false);
  // The normal's third part stands in z or in w.
  if (!sum || !bend || bend->at < sum->behind || tokens[bend->normal_at + 1] != sum->normal) return {};
  if (sum->normal_mask != XYZ && sum->normal_mask != (XY | W)) return {};
  const size_t input_chunk = parts::FindChunk(code, program, "ISGN");
  const size_t output_chunk = parts::FindChunk(code, program, "OSGN");
  std::vector<parts::Element> inputs;
  std::vector<parts::Element> outputs;
  if (input_chunk == program.offsets.size() || output_chunk == program.offsets.size()) return {};
  if (!parts::ReadElements(code, program, input_chunk, &inputs) || !parts::ReadElements(code, program, output_chunk, &outputs)) return {};
  if (outputs.size() != WATER_LOBE_TARGET) return {};
  for (uint32_t target = 0; target < WATER_LOBE_TARGET; ++target) {
    if (!parts::Named(outputs[target], "sv_target") || outputs[target].reg != target) return {};
  }
  outputs.push_back({.name = outputs[0].name, .index = WATER_LOBE_TARGET, .system_value = outputs[0].system_value, .component_type = parts::TYPE_UINT,
                     .reg = WATER_LOBE_TARGET, .mask = 0x3, .rw_mask = 0xC});

  // Swizzles: the normal's x, y, z, and its x and z, out of the temporary as the game lays it out.
  const bool in_z = sum->normal_mask == XYZ;
  constexpr uint32_t ALL = 0xE4;                    // xyzw
  constexpr uint32_t XYZX = 0x24;                   // xyzx
  const uint32_t normal_xyz = in_z ? 0x24u : 0x34u;  // xyzx or xywx
  const uint32_t ends = in_z ? 0x08u : 0x0Cu;        // xzxx or xwxx
  constexpr uint32_t XYZZ = 0xA4;                   // xyzz
  const uint32_t game = tokens[sum->temps_at + 1];  // the game's n, laid out as it was
  const uint32_t view = game + 1;                   // to the eye; w: G.V, then its share of .4
  const uint32_t flat = game + 2;                   // hers; w: whether the game's stays
  const auto temp = [](uint32_t reg, uint32_t swizzle) -> std::vector<uint32_t> { return {0x00100006u | (swizzle << 4), reg}; };
  const auto lane = [](uint32_t reg, uint32_t index) -> std::vector<uint32_t> { return {0x0010000Au | (index << 4), reg}; };
  const auto into = [](uint32_t reg, uint32_t mask) -> std::vector<uint32_t> { return {parts::MaskedOperand(parts::OPERAND_TEMP, mask), reg}; };
  const auto target = [](uint32_t mask) -> std::vector<uint32_t> { return {parts::MaskedOperand(parts::OPERAND_OUTPUT, mask), WATER_LOBE_TARGET}; };
  const auto number = [](float value) -> std::vector<uint32_t> { return {dxbc::IMMEDIATE_SCALAR, std::bit_cast<uint32_t>(value)}; };
  const auto bits = [](uint32_t value) -> std::vector<uint32_t> { return {dxbc::IMMEDIATE_SCALAR, value}; };
  const auto up = [](float value) -> std::vector<uint32_t> { return {0x00004002u, 0u, std::bit_cast<uint32_t>(value), 0u, 0u}; };
  std::vector<uint32_t> added;
  const auto emit = [&added](uint32_t opcode, std::initializer_list<std::vector<uint32_t>> operands) {
    const size_t at = added.size();
    added.push_back(opcode);
    for (const auto& operand : operands) added.insert(added.end(), operand.begin(), operand.end());
    added[at] |= static_cast<uint32_t>(added.size() - at) << 24;
  };
  emit(dxbc::OP_MOV, {into(game, sum->normal_mask), temp(sum->normal, ALL)});
  // camera_VS_PS c0.xyz (b0 in all five) less the water's place
  emit(dxbc::OP_ADD, {into(view, XYZ), {0x00208246u, 0u, 0u}, {0x80101246u, 0x00000041u, water.world_input}});
  emit(dxbc::OP_DP3, {into(view, W), temp(view, XYZX), temp(view, XYZX)});
  emit(dxbc::OP_RSQ, {into(view, W), lane(view, 3)});
  emit(dxbc::OP_MUL, {into(view, W), lane(view, 3), lane(view, 1)});
  emit(dxbc::OP_GE, {into(flat, W), lane(view, 3), number(THRESHOLD)});
  emit(dxbc::OP_MAX, {into(view, W), lane(view, 3), number(0.f)});
  emit(dxbc::OP_MUL, {into(view, W), lane(view, 3), number(1.f / THRESHOLD)});
  // G + share x (n - G)
  emit(dxbc::OP_ADD, {into(flat, XYZ), temp(sum->normal, normal_xyz), up(-1.f)});
  emit(dxbc::OP_MAD, {into(flat, XYZ), temp(flat, XYZX), temp(view, 0xFF), up(1.f)});
  emit(dxbc::OP_DP3, {into(view, X), temp(flat, XYZX), temp(flat, XYZX)});
  emit(dxbc::OP_RSQ, {into(view, X), lane(view, 0)});
  emit(dxbc::OP_MUL, {into(flat, XYZ), temp(flat, XYZX), temp(view, 0x00)});
  emit(dxbc::OP_MOVC, {into(sum->normal, sum->normal_mask), temp(flat, 0xFF), temp(sum->normal, ALL), temp(flat, XYZZ)});
  // o4.x = ftou(n.x 32767 + 32768.5) | ftou(n.z 32767 + 32768.5) << 16, as PatchWaterWidths: never 0; o4.y: no spread
  emit(dxbc::OP_MAD, {into(view, XY), temp(sum->normal, ends), number(32767.f), number(32768.5f)});
  emit(dxbc::OP_FTOU, {into(view, XY), temp(view, ALL)});
  emit(dxbc::OP_ISHL, {into(view, Y), lane(view, 1), bits(16)});
  emit(dxbc::OP_OR, {target(X), lane(view, 0), lane(view, 1)});
  emit(dxbc::OP_MOV, {target(Y), bits(LEVEL_WATER)});

  // The bend, and what PatchWaveNormal reads right before it: the game's n.
  tokens[bend->normal_at + 1] = game;
  int written = 0;
  for (size_t at = sum->behind; at < bend->at; at += dxbc::Length(tokens, at)) {
    if ((tokens[at] & 0x7FF) != dxbc::OP_MAD) continue;
    const size_t end = at + dxbc::Length(tokens, at);
    size_t next = parts::FirstOperand(tokens, at);
    std::array<dxbc::Operand, 3> operands;
    for (auto& operand : operands) next += dxbc::ParseOperand(tokens, next, end, &operand);
    const auto& [destination, source, scale] = operands;
    if (source.type != 0 || source.index[0] != sum->normal || scale.type != dxbc::OPERAND_IMMEDIATE) continue;
    if (scale.values[0] != std::bit_cast<uint32_t>(2047.f)) continue;
    if (source.modified) return {};
    tokens[source.at + 1] = game;
    ++written;
  }
  if (written > 1) return {};
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(sum->behind), added.begin(), added.end());
  const std::array<uint32_t, 3> declaration = {dxbc::OP_DCL_OUTPUT | (3u << 24), parts::MaskedOperand(parts::OPERAND_OUTPUT, XY), WATER_LOBE_TARGET};
  tokens[sum->temps_at + 1] += 3;
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(sum->temps_at), declaration.begin(), declaration.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return parts::ReplaceChunks(code, program, input_chunk, output_chunk, inputs, outputs);
}

// A water shader cut off right behind its wave's normal, for the map of the waves (water_light.hpp): o0 = (normal.x, 0, normal.z, 1),
// its other outputs 0. Rivers and planes: before the bend (FindWaveBend). Battle seas, the two that bend nothing too: before the first
// dp3 of the normal with -sun_direction (lighting_VS_PS c0.yzw). Empty: not as expected, or a pixel could be dropped before.
inline std::vector<uint8_t> PatchWaveMap(std::span<const uint8_t> code, const WaterShader& water) {
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  size_t cut = 0;
  uint32_t normal = 0;                    // its temporary
  std::array<uint32_t, 2> components = {};  // of its x and z
  if (water.sea_slot == 0) {
    const auto bend = FindWaveBend(tokens, water.bend);
    if (!bend) return {};
    cut = bend->at;
    normal = tokens[bend->normal_at + 1];
    components = {(tokens[bend->normal_at] >> 4) & 3, (tokens[bend->normal_at] >> 6) & 3};
  }
  std::vector<uint32_t> ending;
  int nesting = 0;
  for (size_t at = 2; at < tokens.size() && (cut == 0 || at < cut);) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0 || opcode == dxbc::OP_DISCARD || opcode == dxbc::OP_RET || opcode == dxbc::OP_RETC) return {};
    if (opcode == dxbc::OP_DCL_OUTPUT && tokens[at + 2] != 0) {
      ending.insert(ending.end(), {dxbc::OP_MOV | (8u << 24), tokens[at + 1], tokens[at + 2], 0x00004002, 0u, 0u, 0u, 0u});
    }
    if (opcode == dxbc::OP_ENDIF || opcode == dxbc::OP_ENDLOOP || opcode == dxbc::OP_ENDSWITCH) --nesting;
    if (opcode == dxbc::OP_IF || opcode == dxbc::OP_LOOP || opcode == dxbc::OP_SWITCH) ++nesting;
    if (cut == 0 && opcode == dxbc::OP_DP3) {
      std::array<dxbc::Operand, 3> operands;
      size_t next = dxbc::internal::FirstOperand(tokens, at);
      for (auto& operand : operands) next += dxbc::ParseOperand(tokens, next, at + length, &operand);
      const auto& [destination, first, sun] = operands;
      constexpr uint32_t YZW = 0x39;  // the first three of a swizzle
      if (sun.type == 8 && sun.negated && !sun.relative && sun.index == std::array<uint32_t, 2>{water.lighting_slot, 0} && (sun.select & 0x3F) == YZW) {
        if (nesting != 0 || first.type != 0 || first.mode != 1 || first.modified) return {};
        cut = at;
        normal = first.index[0];
        components = {first.select & 3, (first.select >> 4) & 3};
      }
    }
    at += length;
  }
  if (cut == 0 || nesting != 0) return {};
  const uint32_t swizzle = components[0] | (components[0] << 2) | (components[1] << 4) | (components[1] << 6);
  tokens.resize(cut);
  tokens.insert(tokens.end(), {
      dxbc::OP_MOV | (5u << 24), 0x00102052, 0u, 0x00100006 | (swizzle << 4), normal,                                 // mov o0.xz, rN
      dxbc::OP_MOV | (8u << 24), 0x001020A2, 0u, 0x00004002, 0u, 0u, 0u, std::bit_cast<uint32_t>(1.f),  // mov o0.yw, l(0, 0, 0, 1)
  });
  tokens.insert(tokens.end(), ending.begin(), ending.end());
  tokens.push_back(dxbc::OP_RET | (1u << 24));
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, program);
}

// A water shader that writes its wave's own normal too, for Ray Reconstruction's guides (aa_rr_guides.cs, TW_RR_LATE; empty: not
// as expected). The G-buffer's normal is another where the mirrored ray was folded up. In o1.xyz, the water's albedo: the game
// writes 0, 0, 0 there and its own later passes read w alone. x and z in 12 bits each, 0 to 4095 = -1 to 1, their high 8 in
// o1.x and o1.y, their low 4 in o1.z: never 0, 0, 0, which stays "none written". Before the bend's first instruction (rN: its
// normal; one of the sea shaders' overwrites it), with rT one more temp:
//   mad rT.xy, rN.xz, l(2047), l(2048.5) / round_ni rT.xy, rT.xyxx / mul rT.zw, rT.xxxy, l(1 / 16) / round_ni rT.zw, rT.zzzw /
//   mad rT.xy, rT.zwzz, l(-16), rT.xyxx / mul o1.xy, rT.zwzz, l(1 / 255) / mad rT.x, rT.x, l(16), rT.y / mul o1.z, rT.x, l(1 / 255)
// and mov o1.xyzw, l(0, 0, 0, reflectance) becomes mov o1.w, l(reflectance).
inline std::vector<uint8_t> PatchWaveNormal(std::span<const uint8_t> code, Bend bend) {
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  const auto found = FindWaveBend(tokens, bend);
  if (!found) return {};
  const auto [temps_at, bend_at, normal_at, colour_at] = *found;
  const uint32_t temp = tokens[temps_at + 1];
  const auto bits = [](float value) { return std::bit_cast<uint32_t>(value); };
  std::vector<uint32_t> added = {dxbc::OP_MAD | (15u << 24), 0x00100032, temp, tokens[normal_at], tokens[normal_at + 1]};
  added.insert(added.end(), {
      0x00004002, bits(2047.f), bits(2047.f), 0u, 0u, 0x00004002, bits(2048.5f), bits(2048.5f), 0u, 0u,
      dxbc::OP_ROUND_NI | (5u << 24), 0x00100032, temp, 0x00100046, temp,
      dxbc::OP_MUL | (10u << 24), 0x001000C2, temp, 0x00100406, temp, 0x00004002, 0u, 0u, bits(0.0625f), bits(0.0625f),
      dxbc::OP_ROUND_NI | (5u << 24), 0x001000C2, temp, 0x00100EA6, temp,
      dxbc::OP_MAD | (12u << 24), 0x00100032, temp, 0x00100AE6, temp, 0x00004002, bits(-16.f), bits(-16.f), 0u, 0u, 0x00100046, temp,
      dxbc::OP_MUL | (10u << 24), 0x00102032, 1u, 0x00100AE6, temp, 0x00004002, bits(1.f / 255.f), bits(1.f / 255.f), 0u, 0u,
      dxbc::OP_MAD | (9u << 24), 0x00100012, temp, 0x0010000A, temp, 0x00004001, bits(16.f), 0x0010001A, temp,
      dxbc::OP_MUL | (7u << 24), 0x00102042, 1u, 0x0010000A, temp, 0x00004001, bits(1.f / 255.f),
  });
  const std::array<uint32_t, 5> reflectance = {dxbc::OP_MOV | (5u << 24), 0x00102082, 1u, 0x00004001, tokens[colour_at + 7]};
  // The last place first: the earlier ones stay.
  const auto colour_begin = tokens.begin() + static_cast<ptrdiff_t>(colour_at);
  tokens.erase(std::ranges::copy(reflectance, colour_begin).out, colour_begin + 8);
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(bend_at), added.begin(), added.end());
  ++tokens[temps_at + 1];
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, program);
}

// Beer-Lambert in battle_water and battle_river: every exp(x * log2(e)) of absorption x depth, per channel and for the material's
// opacity. After each `mul rX, rY, l(+-1.442695)`: mul rX, rX, cb11[0].xxxx, which is what looking through 1 / clarity of the depth does.
// An `opacity` operand (Pharaoh's water: exp2(-depth x opacity), no log2(e)): after each mul that reads it. An immediate (Warhammer
// II's linear fades): after each mul or mad that reads it, a div by cb11[0].xxxx where it makes the depth's divisor; with
// `component_only` (Thrones' sea: exp2(depth x -0.4 log2(e)) in one lane) the mul writes that lane alone.
inline std::vector<uint8_t> PatchWaterAbsorption(std::span<const uint8_t> code, const WaterOpacity& opacity) {
  constexpr uint32_t OP_MAD = 50, OP_MUL = 56, OP_DCL_CONSTANT_BUFFER = 89, OP_DCL_TEMPS = 104;
  constexpr uint32_t LOG2_E = 0x3FB8AA3B;
  constexpr uint32_t SIGN = 0x80000000;
  constexpr uint32_t CLARITY_OPERAND = 0x00208006;  // cb[][].xxxx
  const bool immediate = opacity.type == dxbc::OPERAND_IMMEDIATE;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  std::vector<uint32_t> patched(tokens.begin(), tokens.begin() + 2);
  size_t temps_at = 0;
  int found = 0;
  for (size_t at = 2; at < tokens.size();) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode == OP_DCL_TEMPS) temps_at = patched.size();
    if (opcode == OP_DCL_CONSTANT_BUFFER && tokens[at + 2] == WATER_CLARITY_SLOT) return {};
    patched.insert(patched.end(), tokens.begin() + static_cast<ptrdiff_t>(at), tokens.begin() + static_cast<ptrdiff_t>(at + length));
    if (opcode == OP_MUL || (immediate && opcode == OP_MAD)) {
      const size_t destination = dxbc::internal::FirstOperand(tokens, at);
      bool absorption = false;
      if (opacity.type == 0) {
        absorption = std::any_of(tokens.begin() + static_cast<ptrdiff_t>(at + 1), tokens.begin() + static_cast<ptrdiff_t>(at + length),
                                 [](uint32_t token) { return (token & ~SIGN) == LOG2_E; });
      } else {
        dxbc::Operand operand;
        for (size_t next = destination + dxbc::ParseOperand(tokens, destination, at + length, &operand); next < at + length;) {
          const size_t operand_length = dxbc::ParseOperand(tokens, next, at + length, &operand);
          if (operand_length == 0) return {};
          absorption = absorption
                       || (immediate ? (operand.type == opacity.type && operand.values[opacity.component & 3] == opacity.index[0])
                                     : (operand.type == opacity.type && operand.mode == 2 && operand.select == opacity.component && !operand.relative
                                        && operand.index == opacity.index));
          next += operand_length;
        }
      }
      if (absorption) {
        if ((tokens[at] & (1u << 13)) != 0 || (tokens[destination] & 0x001FF003) != 0x00100002) return {};
        const uint32_t lane = 0x10u << (opacity.component & 3);
        if (opacity.component_only && (tokens[destination] & lane) == 0) return {};
        const uint32_t written = (opacity.component_only ? ((tokens[destination] & ~0xF0u) | lane) : tokens[destination]);
        patched.insert(patched.end(), {(opacity.divisor ? dxbc::OP_DIV : OP_MUL) | (8u << 24), written, tokens[destination + 1], 0x00100E46,
                                       tokens[destination + 1], CLARITY_OPERAND, WATER_CLARITY_SLOT, 0u});
        ++found;
      }
    }
    at += length;
  }
  if (temps_at == 0 || found == 0) return {};
  const std::array<uint32_t, 4> declaration = {OP_DCL_CONSTANT_BUFFER | (4u << 24), 0x00208E46, WATER_CLARITY_SLOT, 1u};
  patched.insert(patched.begin() + static_cast<ptrdiff_t>(temps_at), declaration.begin(), declaration.end());
  patched[1] = static_cast<uint32_t>(patched.size());
  tokens = std::move(patched);
  return dxbc::Write(code, program);
}

// battle_water and battle_river (WH3): the refraction's depth test rebuilds a position from the projected pixel rP as
// NDC = rP x g_screen_size.zw x (2, -2) + (-1, 1), the texture's share, not the view's. Below 100% (the view in the target's
// top-left) the position lands off and the test picks the wrong refraction along the shore. Each such mad (its source last made,
// without a branch between, by `mul rY, rP, cb0[37].zw` from a temporary) takes (rP - g_viewport_origin) x g_viewport_dimensions.zw
// instead: two instructions before it, the same values at 100%. camera_VS_PS at b0 by the shaders' RDEF: g_screen_size c37,
// g_viewport_dimensions c39, g_viewport_origin c40. `sites`: how many were patched (empty code: none).
inline std::vector<uint8_t> PatchWaterScaleLine(std::span<const uint8_t> code, int* sites) {
  constexpr uint32_t OP_MAD = 50, OP_MUL = 56, OP_DCL_CONSTANT_BUFFER = 89;
  constexpr uint32_t SCREEN_SIZE = 37, VIEWPORT_DIMENSIONS = 39, VIEWPORT_ORIGIN = 40;
  constexpr uint32_t TWO = 0x40000000, MINUS_TWO = 0xC0000000, ONE = 0x3F800000, MINUS_ONE = 0xBF800000;
  // Branches, loops, calls: a writer before one of them isn't provably the last.
  constexpr std::array<uint32_t, 18> FLOW = {2, 3, 4, 5, 6, 7, 8, 10, 18, 21, 22, 23, 31, 44, 48, 62, 63, 76};
  *sites = 0;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  std::vector<size_t> starts;
  bool camera_declared = false;
  for (size_t at = 2; at < tokens.size();) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    if ((tokens[at] & 0x7FF) == OP_DCL_CONSTANT_BUFFER && length == 4 && tokens[at + 2] == 0 && tokens[at + 3] > VIEWPORT_ORIGIN) camera_declared = true;
    starts.push_back(at);
    at += length;
  }
  if (!camera_declared) return {};
  const auto parse = [&](size_t instruction, std::array<dxbc::Operand, 4>* operands) {
    const size_t at = starts[instruction];
    const size_t end = at + dxbc::Length(tokens, at);
    size_t next = dxbc::internal::FirstOperand(tokens, at);
    size_t count = 0;
    while (next < end && count < operands->size()) {
      const size_t length = dxbc::ParseOperand(tokens, next, end, &(*operands)[count]);
      if (length == 0) return size_t{0};
      next += length;
      ++count;
    }
    return count;
  };
  // A temporary's components (mask) written by instruction `instruction`: every 4-component temp operand in mask mode.
  const auto writes = [&](size_t instruction, uint32_t reg, uint32_t mask) {
    std::array<dxbc::Operand, 4> operands = {};
    const size_t count = parse(instruction, &operands);
    for (size_t index = 0; index < count; ++index) {
      const auto& operand = operands[index];
      if (operand.type == 0 && operand.mode == 0 && (tokens[operand.at] & 3) == 2 && operand.index[0] == reg && (operand.select & mask) != 0) return true;
    }
    return false;
  };
  // (mad's index, mul's source temporary, its components for the mad's x and y)
  std::vector<std::array<size_t, 4>> found;
  for (size_t mad = 0; mad < starts.size(); ++mad) {
    const size_t at = starts[mad];
    if ((tokens[at] & 0x7FF) != OP_MAD || (tokens[at] & (1u << 13)) != 0) continue;
    std::array<dxbc::Operand, 4> operands = {};
    if (parse(mad, &operands) != 4) continue;
    const auto& [destination, source, scale, offset] = operands;
    if (destination.type != 0 || destination.mode != 0 || destination.select != 0x3 || destination.length != 2 || source.type != 0 || source.mode != 1
        || source.modified || source.length != 2 || scale.type != dxbc::OPERAND_IMMEDIATE || offset.type != dxbc::OPERAND_IMMEDIATE
        || scale.values[0] != TWO || scale.values[1] != MINUS_TWO || offset.values[0] != MINUS_ONE || offset.values[1] != ONE) {
      continue;
    }
    const uint32_t first = source.select & 3;
    const uint32_t second = (source.select >> 2) & 3;
    const uint32_t read_mask = (1u << first) | (1u << second);
    for (size_t before = mad; before-- > 0;) {
      const uint32_t opcode = tokens[starts[before]] & 0x7FF;
      if (std::ranges::find(FLOW, opcode) != FLOW.end()) break;
      if (!writes(before, source.index[0], read_mask)) continue;
      std::array<dxbc::Operand, 4> mul = {};
      if (opcode != OP_MUL || (tokens[starts[before]] & (1u << 13)) != 0 || parse(before, &mul) != 3) break;
      const auto& made = mul[0];
      const auto& position = mul[1];
      const auto& screen = mul[2];
      const auto component = [](const dxbc::Operand& operand, uint32_t index) { return (operand.select >> (2 * index)) & 3; };
      if (made.index[0] != source.index[0] || (made.select & read_mask) != read_mask || position.type != 0 || position.mode != 1
          || position.modified || screen.type != 8 || screen.mode != 1 || screen.modified || screen.relative || screen.index[0] != 0
          || screen.index[1] != SCREEN_SIZE || component(screen, first) != 2 || component(screen, second) != 3) {
        break;
      }
      const uint32_t x = component(position, first);
      const uint32_t y = component(position, second);
      // rP's x and y unchanged between the mul and the mad.
      bool kept = true;
      for (size_t between = before + 1; between < mad && kept; ++between) kept = !writes(between, position.index[0], (1u << x) | (1u << y));
      if (kept) found.push_back({mad, position.index[0], x, y});
      break;
    }
  }
  if (found.empty()) return {};
  // Back to front: earlier positions stay valid.
  for (auto site = found.rbegin(); site != found.rend(); ++site) {
    const auto [mad, position, x, y] = *site;
    const size_t at = starts[mad];
    const size_t source_at = dxbc::internal::FirstOperand(tokens, at) + 2;
    const uint32_t result = tokens[source_at - 1];
    // The mad reads rX.xyxx.
    tokens[source_at] = 0x00100046;
    tokens[source_at + 1] = result;
    const std::array<uint32_t, 17> added = {
        // add rX.xy, rP.(x)(y)xx, -cb0[40].xyxx
        dxbc::OP_ADD | (9u << 24), 0x00100032, result, 0x00100006 | (static_cast<uint32_t>(x) << 4) | (static_cast<uint32_t>(y) << 6), static_cast<uint32_t>(position),
        0x80208046, 0x00000041, 0u, VIEWPORT_ORIGIN,
        // mul rX.xy, rX.xyxx, cb0[39].zwzz
        OP_MUL | (8u << 24), 0x00100032, result, 0x00100046, result, 0x00208AE6, 0u, VIEWPORT_DIMENSIONS,
    };
    tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(at), added.begin(), added.end());
  }
  tokens[1] = static_cast<uint32_t>(tokens.size());
  *sites = static_cast<int>(found.size());
  return dxbc::Write(code, program);
}

// The game's bytes as created, last of all patches (an init callback, the addon registers it where it has material_water shaders).
inline void OnInitMaterialWater(renodx::utils::pipeline::PipelineInfo* info, uint32_t subobject_count, const reshade::api::pipeline_subobject* subobjects) {
  for (const auto& identity : info->shader_details) {
    const auto water = std::ranges::find(water_shaders, identity.shader_hash, &WaterShader::hash);
    if (water == water_shaders.end() || !water->material_water) continue;
    for (uint32_t index = 0; index < subobject_count; ++index) {
      if (subobjects[index].type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
      const auto* desc = static_cast<const reshade::api::shader_desc*>(subobjects[index].data);
      if (desc == nullptr || desc->code == nullptr) continue;
      const auto* bytes = static_cast<const uint8_t*>(desc->code);
      const std::unique_lock lock(water_mutex);
      material_waters[water->hash] = {.code = std::vector<uint8_t>(bytes, bytes + desc->code_size)};
    }
  }
}

// The game creates a pipeline: the water shaders with the caustics and their wave's normal (renodx keeps their original hash;
// one the render scale patched first by its hash).
inline bool OnCreateWater(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                   const reshade::api::pipeline_subobject* subobjects) {
  if (device->get_api() != reshade::api::device_api::d3d11) return false;
  bool modified = false;
  for (uint32_t index = 0; index < subobject_count; ++index) {
    if (subobjects[index].type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
    auto* desc = static_cast<reshade::api::shader_desc*>(subobjects[index].data);
    if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    const std::span<const uint8_t> code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    const auto scaled = view_share::OriginalHash(desc->code);
    const uint32_t hash = scaled.value_or(renodx::utils::hash::ComputeCRC32(code.data(), code.size()));
    const auto water = std::ranges::find(water_shaders, hash, &WaterShader::hash);
    if (water == water_shaders.end() || water->material_water || (!water->caustics && water->bend == Bend::NONE)) continue;
    const std::unique_lock lock(water_mutex);
    auto [entry, added] = water_patched.try_emplace(hash);
    if (added) {
      if (water->caustics) {
        entry->second = (light_from_waves ? PatchWaterLight(code, *water) : PatchWaterCaustics(code, *water));
        renodx::utils::log::i(std::format("[Total War] Water Caustics: water shader {:08X} {}", hash,
                                          entry->second.empty() ? "not as expected, left as it is." : "patched."));
        if (light_from_waves) {
          auto& wave_map = wave_map_shaders[hash];
          wave_map = PatchWaveMap(code, *water);
          if (wave_map.empty()) renodx::utils::log::i(std::format("[Total War] Water Caustics: the waves of water shader {:08X} are not as expected.", hash));
        }
      }
      if (water->bend != Bend::NONE) {
        const std::span<const uint8_t> caustics = entry->second;
        std::vector<uint8_t> with_normal = PatchWaveNormal(caustics.empty() ? code : caustics, water->bend);
        renodx::utils::log::i(std::format("[Total War] Water: the wave's normal of shader {:08X} {}", hash,
                                          with_normal.empty() ? "not as expected, not written." : "written for Ray Reconstruction."));
        if (!with_normal.empty()) entry->second = std::move(with_normal);
      }
    }
    if (entry->second.empty()) continue;
    desc->code = entry->second.data();
    desc->code_size = entry->second.size();
    view_share::Repatched(code.data(), desc->code, hash);
    modified = true;
  }
  return modified;
}

static std::atomic_bool water_drawn = false;  // logged once: which water shader the game draws

constexpr auto OnWaterDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  if (!water_drawn.exchange(true)) {
    renodx::utils::log::i(std::format("[Total War] Water: first draw of shader {:08X} (Clarity {}, Caustics {}).",
                                      command.matched_shader_hash, water_clarity, water_caustics));
  }
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  // Water Caustics: the tile made at the frame's first water draw, bound at t51 for the draw.
  auto& caustics = caustics_objects;
  const bool tile = water_caustics > 0.f && !light_from_waves;
  const uint64_t now = GetTickCount64();
  const uint64_t retry_tick = now / 16;
  if (tile && (caustics.device != device || (!caustics.srv && !caustics.again.Waits(retry_tick)))) {
    caustics = {.device = device, .again = (caustics.device == device ? caustics.again : AskAgain{})};
    const D3D11_TEXTURE2D_DESC tile_desc = {.Width = WATER_CAUSTICS_SIZE, .Height = WATER_CAUSTICS_SIZE, .MipLevels = 1, .ArraySize = 1,
                                            .Format = DXGI_FORMAT_R16_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                            .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Texture2D> tile;
    const bool made = SUCCEEDED(device->CreateComputeShader(__water_caustics.data(), __water_caustics.size(), nullptr, caustics.shader.GetAddressOf()))
                      && SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, caustics.constants.GetAddressOf()))
                      && SUCCEEDED(device->CreateTexture2D(&tile_desc, nullptr, tile.GetAddressOf()))
                      && SUCCEEDED(device->CreateShaderResourceView(tile.Get(), nullptr, caustics.srv.GetAddressOf()))
                      && SUCCEEDED(device->CreateUnorderedAccessView(tile.Get(), nullptr, caustics.uav.GetAddressOf()));
    if (made) {
      caustics.again = {};
    } else {
      caustics.srv.Reset();
      if (caustics.again.Failed(retry_tick)) {
        renodx::utils::log::w("[Total War] Water Caustics: could not create their objects: off until it can.");
      }
    }
  }
  const bool caustics_on = tile && caustics.srv;
  if (caustics_on) {
    if (now > caustics.made_tick + 4) {
      caustics.made_tick = now;
      const rt_scene::internal::ComputeState kept(native);
      const std::array<float, 4> constants = {static_cast<float>(now % 3600000) / 1000.f, water_caustics, 0.f, 0.f};
      native->UpdateSubresource(caustics.constants.Get(), 0, nullptr, constants.data(), 0, 0);
      native->CSSetShader(caustics.shader.Get(), nullptr, 0);
      native->CSSetUnorderedAccessViews(0, 1, caustics.uav.GetAddressOf(), nullptr);
      native->CSSetConstantBuffers(0, 1, caustics.constants.GetAddressOf());
      native->Dispatch(WATER_CAUSTICS_SIZE / 8, WATER_CAUSTICS_SIZE / 8, 1);
    }
    native->PSSetShaderResources(WATER_CAUSTICS_SLOT, 1, caustics.srv.GetAddressOf());
  }
  const auto& water = *std::ranges::find(water_shaders, command.matched_shader_hash, &WaterShader::hash);
  if (water.material_water) {
    const bool clarity_on = std::abs(water_clarity - 1.f) >= 0.01f;
    // Below 100% (the view in its target's top-left) the patched copy runs for its refraction's line (PatchWaterScaleLine).
    D3D11_VIEWPORT viewport = {};
    UINT viewport_count = 1;
    native->RSGetViewports(&viewport_count, &viewport);
    ComPtr<ID3D11RenderTargetView> target_view;
    native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
    ComPtr<ID3D11Resource> target_resource;
    if (target_view) target_view->GetResource(target_resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> target_texture;
    D3D11_TEXTURE2D_DESC target_desc = {};
    if (target_resource && SUCCEEDED(target_resource.As(&target_texture))) target_texture->GetDesc(&target_desc);
    const bool scaled = viewport_count == 1 && target_desc.Width != 0
                        && (viewport.Width + 0.5f < static_cast<float>(target_desc.Width) || viewport.Height + 0.5f < static_cast<float>(target_desc.Height));
    ComPtr<ID3D11PixelShader> patched;
    auto& material = material_objects;
    if (clarity_on || caustics_on || scaled) {
      const std::unique_lock lock(water_mutex);
      if (material.device != device) {
        const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
        material = {.device = device};
        device->CreateBuffer(&constants_desc, nullptr, material.constants.GetAddressOf());
        for (auto& [hash, entry] : material_waters) entry = {.code = std::move(entry.code)};
      }
      if (const auto entry = material_waters.find(water.hash); entry != material_waters.end()) {
        if (!entry->second.patched && !entry->second.refused) {
          // Caustics off (Pharaoh's campaign water): the game's code.
          std::vector<uint8_t> code = (water.caustics ? PatchWaterCaustics(entry->second.code, water) : entry->second.code);
          if (!code.empty()) code = PatchWaterAbsorption(code, water.opacity);
          int line_sites = 0;
          if (!code.empty()) {
            if (auto lined = PatchWaterScaleLine(code, &line_sites); !lined.empty()) code = std::move(lined);
          }
          entry->second.refused = code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, entry->second.patched.GetAddressOf()));
          renodx::utils::log::i(std::format("[Total War] Water: shader {:08X} {} (refraction's line below 100%: {} site(s)).", water.hash,
                                            entry->second.refused ? "not as expected, stays the game's" : "patched", line_sites));
        }
        patched = entry->second.patched;
      }
    }
    if (!patched || !material.constants) {
      if (caustics_on) {
        ID3D11ShaderResourceView* no_view = nullptr;
        native->PSSetShaderResources(WATER_CAUSTICS_SLOT, 1, &no_view);
      }
      return {};
    }
    if (material.written != water_clarity) {
      material.written = water_clarity;
      const std::array<float, 4> constants = {1.f / water_clarity, 0.f, 0.f, 0.f};
      native->UpdateSubresource(material.constants.Get(), 0, nullptr, constants.data(), 0, 0);
    }
    native->PSGetShader(material.game_shader.GetAddressOf(), nullptr, nullptr);
    native->PSGetConstantBuffers(WATER_CLARITY_SLOT, 1, material.game_constants.GetAddressOf());
    native->PSSetShader(patched.Get(), nullptr, 0);
    native->PSSetConstantBuffers(WATER_CLARITY_SLOT, 1, material.constants.GetAddressOf());
    return {.finalize_callback = [](Context& post, const void*) {
      auto* post_native = reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native());
      post_native->PSSetShader(material_objects.game_shader.Get(), nullptr, 0);
      post_native->PSSetConstantBuffers(WATER_CLARITY_SLOT, 1, material_objects.game_constants.GetAddressOf());
      material_objects.game_shader.Reset();
      material_objects.game_constants.Reset();
      ID3D11ShaderResourceView* no_view = nullptr;
      post_native->PSSetShaderResources(WATER_CAUSTICS_SLOT, 1, &no_view);
    }};
  }
  // Water Clarity.
  const UINT lighting_slot = water.lighting_slot;
  ComPtr<ID3D11Buffer> game_lighting;
  if (std::abs(water_clarity - 1.f) >= 0.01f) native->PSGetConstantBuffers(lighting_slot, 1, game_lighting.GetAddressOf());
  D3D11_BUFFER_DESC game_desc = {};
  if (game_lighting) game_lighting->GetDesc(&game_desc);
  const bool sea = water.sea_slot != 0;
  auto& objects = water_objects[sea ? 1 : 0];
  if (game_lighting && (objects.device != device || (objects.bytes != game_desc.ByteWidth && !objects.again.Waits(retry_tick)))) {
    objects = {.device = device, .again = (objects.device == device ? objects.again : AskAgain{})};
    const D3D11_BUFFER_DESC raw_in = {.ByteWidth = game_desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                      .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    const D3D11_BUFFER_DESC raw_out = {.ByteWidth = game_desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                       .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    const D3D11_BUFFER_DESC lighting_desc = {.ByteWidth = game_desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX};
    srv_desc.BufferEx = {.FirstElement = 0, .NumElements = game_desc.ByteWidth / 4, .Flags = D3D11_BUFFEREX_SRV_FLAG_RAW};
    D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
    uav_desc.Buffer = {.FirstElement = 0, .NumElements = game_desc.ByteWidth / 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW};
    const bool made = SUCCEEDED(device->CreateComputeShader(__water_clarity.data(), __water_clarity.size(), nullptr, objects.shader.GetAddressOf()))
                      && SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, objects.constants.GetAddressOf()))
                      && SUCCEEDED(device->CreateBuffer(&raw_in, nullptr, objects.copied.GetAddressOf()))
                      && SUCCEEDED(device->CreateShaderResourceView(objects.copied.Get(), &srv_desc, objects.copied_srv.GetAddressOf()))
                      && SUCCEEDED(device->CreateBuffer(&raw_out, nullptr, objects.clarified.GetAddressOf()))
                      && SUCCEEDED(device->CreateUnorderedAccessView(objects.clarified.Get(), &uav_desc, objects.clarified_uav.GetAddressOf()))
                      && SUCCEEDED(device->CreateBuffer(&lighting_desc, nullptr, objects.lighting.GetAddressOf()));
    if (made) {
      objects.bytes = game_desc.ByteWidth;
      objects.again = {};
    } else if (objects.again.Failed(retry_tick)) {
      renodx::utils::log::w("[Total War] Water Clarity: could not create its objects: the game's water until it can.");
    }
  }
  if (!game_lighting || objects.bytes != game_desc.ByteWidth) {
    if (!caustics_on) return {};
    return {.finalize_callback = [](Context& post, const void*) {
      ID3D11ShaderResourceView* no_view = nullptr;
      reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native())->PSSetShaderResources(WATER_CAUSTICS_SLOT, 1, &no_view);
    }};
  }
  // Once a frame (its water draws share the game's lighting buffer; the river is dozens of draws).
  if (now > objects.made_tick + 4 || objects.source != game_lighting.Get()) {
    objects.made_tick = now;
    objects.source = game_lighting.Get();
    const rt_scene::internal::ComputeState kept(native);
    native->CopyResource(objects.copied.Get(), game_lighting.Get());
    const std::array<uint32_t, 4> constants = {objects.bytes / 4, std::bit_cast<uint32_t>(1.f / water_clarity), (sea ? 1u : 0u), 0u};
    native->UpdateSubresource(objects.constants.Get(), 0, nullptr, constants.data(), 0, 0);
    native->CSSetShader(objects.shader.Get(), nullptr, 0);
    native->CSSetShaderResources(0, 1, objects.copied_srv.GetAddressOf());
    native->CSSetUnorderedAccessViews(0, 1, objects.clarified_uav.GetAddressOf(), nullptr);
    native->CSSetConstantBuffers(0, 1, objects.constants.GetAddressOf());
    native->Dispatch(((objects.bytes / 4) + 63) / 64, 1, 1);
    ID3D11UnorderedAccessView* no_uav = nullptr;
    native->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
    native->CopyResource(objects.lighting.Get(), objects.clarified.Get());
  }
  objects.game_lighting = std::move(game_lighting);
  objects.lighting_slot = lighting_slot;
  water_drawn_with = &objects;
  native->PSSetConstantBuffers(lighting_slot, 1, objects.lighting.GetAddressOf());
  if (!std::exchange(objects.logged, true)) {
    renodx::utils::log::i("[Total War] Water Clarity: applied at a water draw (", objects.bytes, " bytes of lighting constants).");
  }
  return {.finalize_callback = [](Context& post, const void*) {
    auto* post_native = reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native());
    post_native->PSSetConstantBuffers(water_drawn_with->lighting_slot, 1, water_drawn_with->game_lighting.GetAddressOf());
    water_drawn_with->game_lighting.Reset();
    ID3D11ShaderResourceView* no_view = nullptr;
    post_native->PSSetShaderResources(WATER_CAUSTICS_SLOT, 1, &no_view);
  }};
};

// After OnWaterDraw at the same draws (Water Clarity's constants bound): what Ray Reconstruction's guides need of the bed.
constexpr auto OnWaterBed = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const auto& water = *std::ranges::find(water_shaders, command.matched_shader_hash, &WaterShader::hash);
  auto* native = anti_aliasing::internal::ImmediateContext(command.cmd_list);
  if (native != nullptr && water.bed_depth_slot != 0) {
    anti_aliasing::KeepWaterBed(native, water.bed_depth_slot, water.refraction_slot, water.lighting_slot, water.sea_slot);
  }
  return {};
};

// The game's device is going away: the water's objects on it with it (the draws make them again).
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  if (caustics_objects.device.Get() == native) {
    caustics_objects = {};
  }
  for (auto& objects : water_objects) {
    if (objects.device.Get() == native) {
      objects = {};
    }
  }
  if (material_objects.device.Get() == native) {
    const std::unique_lock lock(water_mutex);
    material_objects = {};
    for (auto& [hash, entry] : material_waters) entry = {.code = std::move(entry.code)};
  }
}

}  // namespace twattila::water_effects

#endif  // SRC_GAMES_TWATTILA_WATER_EFFECTS_HPP_
