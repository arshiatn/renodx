/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <sstream>
#include <unordered_map>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/format.hpp"
#include "../../utils/hash.hpp"
#include "../../utils/pipeline.hpp"
#include "../twattila/dxbc.hpp"

// Motion of a place that was behind the camera last frame: none [NV: Donut motion_vectors.hlsli:31, "Clip positions behind the camera"].
// The game's calc_motion_vector divides by last frame's w whatever its sign: past the camera that is the place mirrored through the
// screen's middle, a motion across the picture. Every G-buffer shader with that function and motion_vectors.hlsl itself are patched as
// the game creates them; the leaves' and branches' are the add-on's own (shaders/treevelocity00-03).
// test/tw_shogun2_scene part 5: in front of the camera the game's bits in every target, behind it no motion and the rest the game's.
namespace twshogun2::front_motion {

constexpr std::array<uint32_t, 11> HASHES = {
    0x0525CA36, 0x0FBCC65A, 0x2DC21B04, 0x4503BAA2, 0x71795EFB, 0x71813898, 0x82ADE3FD, 0x8A716BD4, 0xE6B8AED4, 0xF2EA92DF,
    0x9B9297EB,  // motion_vectors: all that writes no motion of its own
};

// `code` with no motion where last frame's w is 0 or less: lt rG.x, 0, w before the division by it, and rM, rM, rG.x before the motion's
// last step. Empty: not one such division and one such step.
inline std::vector<uint8_t> Patch(std::span<const uint8_t> code) {
  namespace dxbc = twattila::dxbc;
  constexpr uint32_t PREVIOUS_CLIP_W = 17;       // cb0's row: prev_view_projection's fourth
  constexpr uint32_t OUTPUT_XY = 0x00102032;     // oN.xy (mask)
  constexpr uint32_t TEMP_XYXX = 0x00100046;     // rN.xyxx
  constexpr uint32_t TEMP_XYZW = 0x00100E46;     // rN.xyzw
  constexpr uint32_t TEMP_TO_XYZW = 0x001000F2;  // rN.xyzw (mask)
  constexpr uint32_t TEMP_TO_X = 0x00100012;     // rN.x (mask)
  constexpr uint32_t TEMP_XXXX = 0x00100006;     // rN.xxxx
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  size_t temps_at = 0;
  size_t divide_at = 0;
  size_t motion_at = 0;
  size_t previous = 0;
  for (size_t at = 2; at < tokens.size();) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode == dxbc::OP_DCL_TEMPS) temps_at = at;
    // dp4 rW.c, position, cb0[17].xyzw, then div rP.xy, clip.xy, rW.c.
    if (opcode == dxbc::OP_DIV && length == 7 && previous != 0 && (tokens[previous] & 0x7FF) == dxbc::OP_DP4 && at - previous == 8
        && ((tokens[previous + 5] >> 12) & 0xFF) == 8 && tokens[previous + 6] == 0 && tokens[previous + 7] == PREVIOUS_CLIP_W
        && tokens[previous + 2] == tokens[at + 6]) {
      if (divide_at != 0) return {};
      divide_at = at;
    }
    if (divide_at != 0 && (opcode == dxbc::OP_ADD || opcode == dxbc::OP_MAD || opcode == dxbc::OP_MUL) && tokens[at + 1] == OUTPUT_XY) {
      if (motion_at != 0 || tokens[at + 3] != TEMP_XYXX) return {};
      motion_at = at;
    }
    previous = at;
    at += length;
  }
  if (temps_at == 0 || divide_at == 0 || motion_at == 0) return {};
  const uint32_t guard = tokens[temps_at + 1]++;
  const uint32_t motion = tokens[motion_at + 4];
  const std::array<uint32_t, 7> cut = {dxbc::OP_AND | (7u << 24), TEMP_TO_XYZW, motion, TEMP_XYZW, motion, TEMP_XXXX, guard};
  const std::array<uint32_t, 7> in_front = {dxbc::OP_LT | (7u << 24), TEMP_TO_X, guard, dxbc::IMMEDIATE_SCALAR, 0,
                                            tokens[divide_at + 5], tokens[divide_at + 6]};
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(motion_at), cut.begin(), cut.end());
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(divide_at), in_front.begin(), in_front.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, program);
}

namespace internal {

struct Runtime {
  std::shared_mutex mutex;
  std::unordered_map<uint32_t, std::vector<uint8_t>> patched;  // by the game's hash (kept: it may create them again)
};

static Runtime runtime;

inline bool OnCreatePipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                             const reshade::api::pipeline_subobject* subobjects) {
  if (device->get_api() != reshade::api::device_api::d3d11) return false;
  bool modified = false;
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    if (subobject.type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
    auto* desc = static_cast<reshade::api::shader_desc*>(subobject.data);
    if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    const std::span<const uint8_t> code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    const uint32_t hash = renodx::utils::hash::ComputeCRC32(code.data(), code.size());
    if (std::ranges::find(HASHES, hash) == HASHES.end()) continue;
    const std::unique_lock lock(runtime.mutex);
    auto [entry, added] = runtime.patched.try_emplace(hash);
    if (added) {
      entry->second = Patch(code);
      std::stringstream s;
      s << "[Shogun 2] Motion behind the camera: " << PRINT_CRC32(hash) << (entry->second.empty() ? " not patched: the game's." : " patched.");
      reshade::log::message(entry->second.empty() ? reshade::log::level::warning : reshade::log::level::info, s.str().c_str());
    }
    if (entry->second.empty()) continue;
    desc->code = entry->second.data();
    desc->code_size = entry->second.size();
    modified = true;
  }
  return modified;
}

}  // namespace internal

// The game's hash of a pipeline's shader, also of one patched here (init_pipeline shows the patched code).
inline uint32_t GameHash(const reshade::api::shader_desc& desc) {
  {
    const std::shared_lock lock(internal::runtime.mutex);
    for (const auto& [hash, patched] : internal::runtime.patched) {
      if (!patched.empty() && patched.data() == desc.code) return hash;
    }
  }
  return renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(desc.code), desc.code_size);
}

// Before the game creates its shaders.
inline void Install() {
  renodx::utils::pipeline::RegisterOnCreateCallback(internal::OnCreatePipeline);
}

inline void Uninstall() {
  renodx::utils::pipeline::UnregisterOnCreateCallback(internal::OnCreatePipeline);
}

}  // namespace twshogun2::front_motion
