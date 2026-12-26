/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/hash.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "../twattila/dxbc.hpp"

// Five of the game's shaders read the depth behind them at the view's uv x the texture's size. Below 100% (the game's Resolution
// Scale, or Upscaling Mode, which writes it) the view is its targets' top-left part, and the read lands 1 / scale too far. The
// game's other shaders turn the uv first, x g_viewport_dimensions.xy x g_screen_size.zw (0260E808, 034010C4): the same two
// instructions here, behind the product. At 100% it is the same whole texel (the product stays within .001 of its middle), so the
// shaders are patched as the game creates them.
namespace twwarhammer3::depth_address {

struct Read {
  uint32_t hash = 0;
  size_t at = 0;  // the token of `mul rD, uv, size`
};
constexpr std::array<Read, 5> READS = {{
    {.hash = 0x9568DAF1, .at = 522},  // battle_river_noheight
    {.hash = 0x9A3034F3, .at = 500},  // battle_river_noheight
    {.hash = 0x71260869, .at = 380},  // vfx_targeting
    {.hash = 0x7973A4E1, .at = 313},  // vfx_custom_decal
    {.hash = 0xDE836EF9, .at = 255},  // vfx_force_field
}};

static std::shared_mutex mutex;
static std::unordered_map<uint32_t, std::vector<uint8_t>> patched;  // by the game's hash (kept: the game may create them again)

// Empty: not as expected.
inline std::vector<uint8_t> Patch(std::span<const uint8_t> code, size_t at) {
  namespace dxbc = twattila::dxbc;
  constexpr uint32_t SCREEN_SIZE = 37, VIEWPORT_DIMENSIONS = 39;  // the camera's, at b0
  constexpr uint32_t MASK_XY = 0x00100032, MASK_ZW = 0x001000C2;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (at + 7 > tokens.size() || tokens[at] != (dxbc::OP_MUL | (7u << 24)) || (tokens[at + 1] != MASK_XY && tokens[at + 1] != MASK_ZW)) return {};
  const bool high = tokens[at + 1] == MASK_ZW;
  const uint32_t mask = tokens[at + 1];
  const uint32_t place = tokens[at + 2];
  const uint32_t own = high ? 0x00100EA6 : 0x00100046;  // .zzzw or .xyxx
  const std::array<uint32_t, 16> added = {
      // mul rD, rD, g_viewport_dimensions.xy
      dxbc::OP_MUL | (8u << 24), mask, place, own, place, high ? 0x00208406u : 0x00208046u, 0u, VIEWPORT_DIMENSIONS,
      // mul rD, rD, g_screen_size.zw
      dxbc::OP_MUL | (8u << 24), mask, place, own, place, high ? 0x00208EA6u : 0x00208AE6u, 0u, SCREEN_SIZE,
  };
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(at + 7), added.begin(), added.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, program);
}

inline bool OnCreate(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                     const reshade::api::pipeline_subobject* subobjects) {
  if (device->get_api() != reshade::api::device_api::d3d11) return false;
  bool modified = false;
  for (uint32_t index = 0; index < subobject_count; ++index) {
    if (subobjects[index].type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
    auto* desc = static_cast<reshade::api::shader_desc*>(subobjects[index].data);
    if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    const std::span<const uint8_t> code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    const uint32_t hash = renodx::utils::hash::ComputeCRC32(code.data(), code.size());
    const auto read = std::ranges::find(READS, hash, &Read::hash);
    if (read == READS.end()) continue;
    const std::unique_lock lock(mutex);
    auto [entry, added] = patched.try_emplace(hash);
    if (added) {
      entry->second = Patch(code, read->at);
      renodx::utils::log::i(std::format("[Warhammer III] Depth address below 100%: shader {:08X} {}", hash,
                                        entry->second.empty() ? "not as expected, left as it is." : "patched."));
    }
    if (entry->second.empty()) continue;
    desc->code = entry->second.data();
    desc->code_size = entry->second.size();
    modified = true;
  }
  return modified;
}

}  // namespace twwarhammer3::depth_address
