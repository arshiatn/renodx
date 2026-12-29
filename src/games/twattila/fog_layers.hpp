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
#include <cstdint>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <unordered_map>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/hash.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "./dxbc.hpp"
#include "./fog_layer_rows.h"
#include "./view_share.hpp"

// Fog Strength on the layers that carry the game's fog themselves: rivers, ropes, nets and sails' edges, ship wakes, dust on ground and
// water, and the see-through and forward-lit builds of the solid shaders (fog_layer_rows.h: the game's 439 and The Dawnless Days' 167).
// The battle fog, laid by the depth of the solid scene, and the lit smoke take it in their own shaders. One strength over all
// densities is NVIDIA's form (dx12_forest_ray_tracing renderer_scene.cpp:1858-1889, its floor compositing.comp.hlsl:543), here as rt_battle_fog.hlsli's
// FogOfStrength: o becomes 1 - max(1 - o, 0.001)^strength; each layer takes it at its own depth (Wronski, "Volumetric Fog", 2014; Hillaire 2015).
// These shaders are patched as the game creates them, ahead of every other patch, which then stands on this one (view_share::Repatched).
namespace twattila::fog_layers {

using Microsoft::WRL::ComPtr;

// The pixel stage's last free slot: no shader of the game or of The Dawnless Days declares b7. It is empty between draws; who binds it takes it
// off in the same draw's finalize_callback (a post callback does not run at a draw that another hook leaves out).
constexpr UINT SLOT = 7;

// `code` with its fog share under the strength in cb7[0].x where cb7[0].y is not 0 (unbound: the game's share, bit for bit). The share is the first
// saturated product behind the only read of the fog's clear distance (fog_VS_PS c2.z; the products before it are the height fog's alone). Empty: not such a
// shader.
inline std::vector<uint8_t> Patch(std::span<const uint8_t> code) {
  constexpr uint32_t TEMP = dxbc::internal::OPERAND_TEMP;
  constexpr uint32_t CONSTANT_BUFFER = 8;
  constexpr uint32_t SATURATE = 1u << 13;
  const auto reflection = dxbc::ReadReflection(code);
  const auto* fog = (reflection ? reflection->FindBinding("fog_VS_PS", dxbc::Reflection::KIND_CONSTANT_BUFFER) : nullptr);
  if (fog == nullptr) return {};
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  size_t temps_at = 0;
  const size_t first_instruction = dxbc::internal::FirstInstruction(tokens, &temps_at);
  if (first_instruction == 0 || temps_at == 0) return {};
  for (size_t at = 2; at < first_instruction; at += dxbc::Length(tokens, at)) {
    if ((tokens[at] & 0x7FF) == dxbc::OP_DCL_CONSTANT_BUFFER && tokens[at + 2] == SLOT) return {};
  }

  size_t clear_distance_reads = 0;
  size_t behind = 0;  // the instruction after the share's
  uint32_t share_register = 0;
  uint32_t share_component = 0;
  for (size_t at = first_instruction; at < tokens.size();) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t end = at + length;
    std::vector<dxbc::Operand> operands;
    for (size_t next = dxbc::internal::FirstOperand(tokens, at); opcode != dxbc::OP_CUSTOMDATA && next < end;) {
      const size_t operand_length = dxbc::ParseOperand(tokens, next, end, &operands.emplace_back());
      if (operand_length == 0) return {};
      next += operand_length;
    }
    // The one component a source reads for a destination of one; 4: several.
    const auto component_of = [](const dxbc::Operand& source) {
      if (source.mode == 2) return source.select & 3;
      return ((source.select == (source.select & 3) * 0x55) ? (source.select & 3) : 4u);
    };
    const bool whole = opcode == dxbc::OP_DP2 || opcode == dxbc::OP_DP3 || opcode == dxbc::OP_DP4;
    const bool reads_clear_distance = operands.size() > 1 && std::ranges::any_of(operands.begin() + 1, operands.end(), [&](const dxbc::Operand& source) {
      if (source.type != CONSTANT_BUFFER || source.relative || source.index != std::array<uint32_t, 2>{fog->slot, 2}) return false;
      if (source.mode == 2) return (source.select & 3) == 2;
      const uint32_t written = ((operands[0].mode == 0 && !whole) ? operands[0].select : 0xFu);
      for (uint32_t component = 0; component < 4; ++component) {
        if (((written >> component) & 1) != 0 && ((source.select >> (2 * component)) & 3) == 2) return true;
      }
      return false;
    });
    clear_distance_reads += reads_clear_distance ? 1 : 0;
    if (clear_distance_reads != 0 && behind == 0 && opcode == dxbc::OP_MUL && (tokens[at] & SATURATE) != 0) {
      if (operands.size() != 3 || operands[0].type != TEMP || operands[0].mode != 0 || std::popcount(operands[0].select & 0xF) != 1) return {};
      for (const dxbc::Operand& factor : std::span(operands).subspan(1)) {
        if (factor.type != TEMP || component_of(factor) > 3) return {};
      }
      behind = end;
      share_register = operands[0].index[0];
      share_component = static_cast<uint32_t>(std::countr_zero(operands[0].select & 0xF));
    }
    at = end;
  }
  if (clear_distance_reads != 1 || behind == 0) return {};

  constexpr uint32_t ONE = 0x3F800000;
  constexpr uint32_t THOUSANDTH = 0x3A83126F;
  constexpr uint32_t NEGATED = 0x41;  // the extended operand token behind it
  constexpr auto CONSTANT = [](uint32_t component) { return 2u | (2u << 2) | (component << 4) | (CONSTANT_BUFFER << 12) | (2u << 20); };
  const auto negated = [](uint32_t component) { return dxbc::internal::ComponentOperand(TEMP, component) | (1u << 31); };
  const uint32_t own = tokens[temps_at]++;
  const uint32_t into = dxbc::internal::MaskedOperand(TEMP, 1);
  const uint32_t from = dxbc::internal::ComponentOperand(TEMP, 0);
  const std::array<uint32_t, 47> strength = {
      dxbc::OP_ADD | (8u << 24), into, own, negated(share_component), NEGATED, share_register, dxbc::IMMEDIATE_SCALAR, ONE,
      dxbc::OP_MAX | (7u << 24), into, own, from, own, dxbc::IMMEDIATE_SCALAR, THOUSANDTH,
      dxbc::OP_LOG | (5u << 24), into, own, from, own,
      dxbc::OP_MUL | (8u << 24), into, own, from, own, CONSTANT(0), SLOT, 0,
      dxbc::OP_EXP | (5u << 24), into, own, from, own,
      dxbc::OP_ADD | (8u << 24), into, own, negated(0), NEGATED, own, dxbc::IMMEDIATE_SCALAR, ONE,
      // movc share, cb7[0].y, own.x, share: its last two tokens below.
      dxbc::OP_MOVC | (10u << 24), dxbc::internal::MaskedOperand(TEMP, 1u << share_component), share_register, CONSTANT(1), SLOT, 0};
  const std::array<uint32_t, 4> choices = {from, own, dxbc::internal::ComponentOperand(TEMP, share_component), share_register};
  auto place = tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(behind), strength.begin(), strength.end());
  tokens.insert(place + static_cast<ptrdiff_t>(strength.size()), choices.begin(), choices.end());
  // Before dcl_temps (the declarations come first).
  constexpr std::array<uint32_t, 4> DECLARATION = dxbc::ConstantBufferDeclaration(SLOT, 1);
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(temps_at - 1), DECLARATION.begin(), DECLARATION.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, program);
}

namespace internal {

// Fog Strength, read at every draw of a layer without the lock.
static std::atomic<float> fog_strength = 1.f;
// The device's slot was looked at and stood empty: at a strength of 1 there is nothing to do.
static std::atomic<bool> slot_free = false;

struct Patched {
  std::vector<uint8_t> before;
  std::vector<uint8_t> after;  // empty: refused
};

struct Runtime {
  std::shared_mutex mutex;
  std::unordered_map<uint32_t, Patched> patched;  // by the game's hash (kept: it may create them again), their bytes stay where they are
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Buffer> buffer;
  float buffer_strength = -1.f;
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
    const uint32_t hash = view_share::OriginalHash(desc->code).value_or(renodx::utils::hash::ComputeCRC32(code.data(), code.size()));
    if (!std::ranges::binary_search(LAYERS, hash)) continue;
    const std::unique_lock lock(runtime.mutex);
    auto [known, added] = runtime.patched.try_emplace(hash);
    auto& [before, after] = known->second;
    if (added) {
      before.assign(code.begin(), code.end());
      after = Patch(code);
      if (after.empty()) {
        renodx::utils::log::w(std::format("[Total War] Fog Strength: shader 0x{:08X} has no fog share to patch, its fog stays the game's.", hash));
      }
    }
    if (after.empty()) continue;
    view_share::Repatched(desc->code, after.data(), hash);
    desc->code = after.data();
    desc->code_size = after.size();
    modified = true;
  }
  return modified;
}

}  // namespace internal

// The game's own code for one made of it here (`code`, by its place), else `code`: for a patch that knows the game's bytes.
inline std::span<const uint8_t> CodeBefore(std::span<const uint8_t> code) {
  const std::shared_lock lock(internal::runtime.mutex);
  for (const auto& [hash, patched] : internal::runtime.patched) {
    if (!patched.after.empty() && patched.after.data() == code.data()) return patched.before;
  }
  return code;
}

// A layer's draw: the strength at cb7 for it. Registered ahead of every other hook of these pixel shaders, so that a second draw which another one makes
// before or after the game's (the late light's dark copy) has it too. Hooks by the vertex shader run before it whatever the order; none of them leaves
// these draws out.
constexpr auto OnFogLayerDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const float strength = internal::fog_strength.load(std::memory_order_relaxed);
  if (strength == 1.f && internal::slot_free.load(std::memory_order_relaxed)) return {};
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return {};
  // No call on the context or the device under the lock: Direct3D destroys what the game let go of inside one, on this thread, and those events take
  // the pipelines' locks, under which CodeBefore asks for this one (view_share.hpp Bind).
  auto& runtime = internal::runtime;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  ComPtr<ID3D11Buffer> buffer;
  bool known = false;
  bool made = false;
  {
    const std::shared_lock lock(runtime.mutex);
    known = runtime.device == device;
    made = known && runtime.buffer_strength == strength;
    if (made) {
      buffer = runtime.buffer;
    }
  }
  if (!known) {
    // Nobody is known to leave anything here; if somebody does, a buffer of ours has to stand there at a strength of 1 too.
    ComPtr<ID3D11Buffer> found;
    native->PSGetConstantBuffers(SLOT, 1, found.GetAddressOf());
    if (found) {
      renodx::utils::log::w("[Total War] Fog Strength: a foreign constant buffer stands at the pixel shaders' slot 7; the fog layers' draws take it off.");
    }
    // A deferred context starts empty and knows nothing.
    internal::slot_free.store(!found && native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE, std::memory_order_relaxed);
  }
  const bool idle = strength == 1.f && internal::slot_free.load(std::memory_order_relaxed);
  if (!made) {
    if (!idle) {
      // A new one for each value: an update would be recorded into this context's list, and another context could read the buffer before it.
      const std::array<float, 4> values = {strength, (strength != 1.f) ? 1.f : 0.f, 0.f, 0.f};
      constexpr D3D11_BUFFER_DESC DESC = {.ByteWidth = sizeof(values), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = values.data()};
      if (const HRESULT result = device->CreateBuffer(&DESC, &initial, buffer.GetAddressOf()); FAILED(result)) {
        renodx::utils::log::e(std::format("[Total War] Fog Strength: its constant buffer could not be made (0x{:08X}): rivers, ropes, wakes and dust keep the game's fog.",
                                          static_cast<uint32_t>(result)));
      }
    }
    ComPtr<ID3D11Buffer> kept = buffer;
    const std::unique_lock lock(runtime.mutex);
    runtime.device.Swap(device);  // the old ones go after the lock
    runtime.buffer.Swap(kept);
    runtime.buffer_strength = idle ? -1.f : strength;  // tried once a value
  }
  if (idle || !buffer) return {};
  native->PSSetConstantBuffers(SLOT, 1, buffer.GetAddressOf());
  return {.finalize_callback = [](Context& drawn, const void*) {
    auto* drawn_native = reinterpret_cast<ID3D11DeviceContext*>(drawn.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&drawn_native);
    if (drawn_native == nullptr) return;
    ID3D11Buffer* none = nullptr;
    drawn_native->PSSetConstantBuffers(SLOT, 1, &none);
  }};
};

// Every present: Fog Strength (1: the game's fog).
inline void Update(float fog_strength) {
  internal::fog_strength.store(std::max(fog_strength, 0.f), std::memory_order_relaxed);
}

// Before the game creates its shaders and before every other patch and hook of them.
inline void Install() {
  renodx::utils::pipeline::RegisterOnCreateCallback(internal::OnCreatePipeline);
  for (const uint32_t hash : LAYERS) {
    renodx::utils::command_action::Register(
        OnFogLayerDraw, {.shader_hash = hash,
                         .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW | renodx::utils::command_action::COMMAND_TYPE_INDIRECT});
  }
}

inline void Uninstall() {
  renodx::utils::pipeline::UnregisterOnCreateCallback(internal::OnCreatePipeline);
  renodx::utils::command_action::Unregister(OnFogLayerDraw);
}

// The game's device is going away: the buffer with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  ComPtr<ID3D11Buffer> buffer;  // these two go after the lock
  ComPtr<ID3D11Device> gone;
  const std::unique_lock lock(internal::runtime.mutex);
  if (internal::runtime.device.Get() != native) return;
  internal::runtime.buffer.Swap(buffer);
  internal::runtime.device.Swap(gone);
  internal::slot_free.store(false, std::memory_order_relaxed);
}

}  // namespace twattila::fog_layers
