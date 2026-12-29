/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <shared_mutex>
#include <span>
#include <unordered_map>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/hash.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "./dxbc.hpp"
#include "./view_share.hpp"

// The interface's 0..1 limit. The game's 8-bit target limited what these pixel shaders write to 0..1 before the blend and took
// not-a-number as 0 (Direct3D 11's rule for UNORM targets); ours is 16-bit float and does neither. Each gets the saturate bit on
// every write of its colour as the game creates it, which does the same to the bit: inside 0..1 nothing changes, so no
// setting and no mode switches it. The lists are each game's own (UI_LIMIT_SHADERS in its addon.cpp): shaders that can leave
// 0..1, by their formula or by a parameter that an interface layout can set. test/tw_ui_limit draws every one.
// Never a shader that writes a depth or the scene through its colour output: there the limit would cut.
namespace twattila::ui_limit {

// `code` with the saturate bit on every instruction that writes output 0. Empty: not patched (not a pixel shader this can
// read, no such write, or one by an instruction that is not in the list below).
inline std::vector<uint8_t> Patch(std::span<const uint8_t> code) {
  constexpr uint32_t SATURATE = 1u << 13;  // D3D10_SB_INSTRUCTION_SATURATE_MASK
  // What writes the colour in every listed shader; each takes the bit.
  constexpr std::array<uint32_t, 8> WRITES = {dxbc::OP_ADD, dxbc::OP_DP3, dxbc::OP_EXP, dxbc::OP_MAD,
                                              dxbc::OP_MAX, dxbc::OP_MOV, dxbc::OP_MOVC, dxbc::OP_MUL};
  dxbc::internal::OpenShader shader;
  if (!dxbc::internal::Open(code, dxbc::internal::PIXEL_PROGRAM, &shader)) return {};
  auto& tokens = shader.program.tokens;
  bool limited = false;
  for (size_t at = shader.first_instruction; at < tokens.size(); at += dxbc::Length(tokens, at)) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode == dxbc::OP_CUSTOMDATA) continue;
    const size_t operand_at = dxbc::internal::FirstOperand(tokens, at);
    const size_t end = at + dxbc::Length(tokens, at);
    if (operand_at == end) continue;  // no operand (ret, else, endif)
    dxbc::Operand target;
    if (dxbc::ParseOperand(tokens, operand_at, end, &target) == 0) return {};
    if (target.type != dxbc::internal::OPERAND_OUTPUT || (!target.relative && target.index[0] != 0)) continue;
    if (target.relative || std::ranges::find(WRITES, opcode) == WRITES.end()) return {};
    tokens[at] |= SATURATE;
    limited = true;
  }
  if (!limited) return {};
  return dxbc::Write(code, shader.program);
}

namespace internal {

struct Runtime {
  std::shared_mutex mutex;
  std::span<const uint32_t> hashes;                            // the game's list (Install)
  std::unordered_map<uint32_t, std::vector<uint8_t>> patched;  // by the game's hash (kept: it may create them again)
};

static Runtime runtime;

inline bool OnCreatePipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                             const reshade::api::pipeline_subobject* subobjects) {
  if (device->get_api() != reshade::api::device_api::d3d11) return false;
  bool modified = false;
  for (uint32_t index = 0; index < subobject_count; ++index) {
    if (subobjects[index].type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
    auto* desc = static_cast<reshade::api::shader_desc*>(subobjects[index].data);
    if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    const std::span<const uint8_t> code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    // The game's hash, also of a shader the render scale patched first.
    const uint32_t hash = view_share::OriginalHash(desc->code).value_or(renodx::utils::hash::ComputeCRC32(code.data(), code.size()));
    const std::unique_lock lock(runtime.mutex);
    if (std::ranges::find(runtime.hashes, hash) == runtime.hashes.end()) continue;
    auto [entry, added] = runtime.patched.try_emplace(hash);
    auto& limited = entry->second;
    if (added) {
      limited = Patch(code);
      renodx::utils::log::i(std::format("[Total War] Interface shader {:08X} {}.", hash, (limited.empty() ? "has no limit to give back" : "limited to 0..1")));
    }
    if (limited.empty()) continue;
    view_share::Repatched(desc->code, limited.data(), hash);
    desc->code = limited.data();
    desc->code_size = limited.size();
    modified = true;
  }
  return modified;
}

}  // namespace internal

// Before the game creates its shaders. `hashes`: the game's list, kept by reference.
inline void Install(std::span<const uint32_t> hashes) {
  {
    const std::unique_lock lock(internal::runtime.mutex);
    internal::runtime.hashes = hashes;
  }
  renodx::utils::pipeline::RegisterOnCreateCallback(internal::OnCreatePipeline);
}

inline void Uninstall() {
  renodx::utils::pipeline::UnregisterOnCreateCallback(internal::OnCreatePipeline);
}

}  // namespace twattila::ui_limit
