/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "../../utils/resource.hpp"
#include "./vfx_patch.hpp"
#include "./vfx_rows.hpp"

// VFX Brightness, Player and Local Light Intensity: the game's effects and lights drawn with vfx_patch.hpp's copy of their own
// shader. A draw whose row is at 1 and whose shader has no opened clamp (SDR: none is open) keeps the game's shader object and pays
// the row's look-up alone.
namespace divinity::vfx_draws {

using Microsoft::WRL::ComPtr;
using vfx_rows::Row;
using vfx_rows::ROW_COUNT;

// The page's rows by Row, 1 the game's.
static std::array<float, ROW_COUNT> gains = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f};

// A texture whose first level, as the game makes it, is one of vfx_rows::FIRE_TEXTURES. Only textures of their sizes and formats are hashed.
inline bool IsFireTexture(const reshade::api::resource_desc& desc, const reshade::api::subresource_data* initial_data) {
  if (initial_data == nullptr || desc.type != reshade::api::resource_type::texture_2d || desc.texture.width != desc.texture.height) return false;
  const auto format = reshade::api::format_to_typeless(desc.texture.format);
  const bool alpha = format == reshade::api::format::bc3_typeless;
  if (!alpha && format != reshade::api::format::bc1_typeless) return false;
  const auto same_kind = [&](const vfx_rows::FireTexture& texture) { return texture.size == desc.texture.width && texture.alpha == alpha; };
  if (std::ranges::none_of(vfx_rows::FIRE_TEXTURES, same_kind)) return false;
  const auto signature = renodx::utils::resource::BuildUploadSignature(desc, initial_data[0], 0u,
                                                                       renodx::utils::resource::ResourceUploadSource::INITIAL_DATA);
  return signature.has_value() && std::ranges::any_of(vfx_rows::FIRE_TEXTURES, [&](const vfx_rows::FireTexture& texture) {
           return same_kind(texture) && texture.crc32 == signature->crc32;
         });
}

namespace internal {

struct Effect {
  Row row = Row::FIRE;
  bool opened_clamp = false;
  bool shared = false;  // vfx_rows::SHARED_SHADERS
  std::vector<uint8_t> code;
  ComPtr<ID3D11PixelShader> patched;
  bool refused = false;
};

static bool hdr = false;
static std::unordered_map<uint32_t, Effect> effects;  // by the game's hash; no entry comes or goes after Install
static std::shared_mutex mutex;                       // the effects' codes and shaders, the device's objects
static ComPtr<ID3D11Device> device;
static std::array<ComPtr<ID3D11Buffer>, ROW_COUNT> constants;
static std::array<vfx_patch::Constants, ROW_COUNT> written;
static std::shared_mutex textures_mutex;
static std::unordered_set<uint64_t> fire_textures;

inline float Gain(Row row) {
  return (row == Row::MARKERS && !hdr) ? 1.f : gains[static_cast<size_t>(row)];
}

inline void OnInitPipeline(renodx::utils::pipeline::PipelineInfo* info, uint32_t subobject_count, const reshade::api::pipeline_subobject* subobjects) {
  for (const auto& identity : info->shader_details) {
    const auto effect = effects.find(identity.shader_hash);
    if (effect == effects.end()) continue;
    for (const auto& subobject : std::span(subobjects, subobject_count)) {
      if (subobject.type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
      const auto* desc = static_cast<const reshade::api::shader_desc*>(subobject.data);
      if (desc == nullptr || desc->code == nullptr) continue;
      const auto* bytes = static_cast<const uint8_t*>(desc->code);
      const std::unique_lock lock(mutex);
      if (effect->second.code.empty()) effect->second.code.assign(bytes, bytes + desc->code_size);
    }
  }
}

inline void OnInitResource(reshade::api::device*, const reshade::api::resource_desc& desc, const reshade::api::subresource_data* initial_data,
                           reshade::api::resource_usage, reshade::api::resource resource) {
  if (!IsFireTexture(desc, initial_data)) return;
  const std::unique_lock lock(textures_mutex);
  if (fire_textures.empty()) renodx::utils::log::i("[Divinity] VFX Brightness: the first fire texture is loaded.");
  fire_textures.insert(resource.handle);
}

inline void OnDestroyResource(reshade::api::device*, reshade::api::resource resource) {
  const std::unique_lock lock(textures_mutex);
  fire_textures.erase(resource.handle);
}

// t0 holds a fire texture.
inline bool ReadsFireTexture(ID3D11DeviceContext* context) {
  ComPtr<ID3D11ShaderResourceView> view;
  context->PSGetShaderResources(0, 1, view.GetAddressOf());
  if (!view) return false;
  ComPtr<ID3D11Resource> texture;
  view->GetResource(texture.GetAddressOf());
  const std::shared_lock lock(textures_mutex);
  return fire_textures.contains(reinterpret_cast<uint64_t>(texture.Get()));
}

// The game's shader object of the draw in hand, put back after it.
static thread_local ComPtr<ID3D11PixelShader> game_shader;

constexpr auto OnEffectDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto& effect = effects.find(command.matched_shader_hash)->second;
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  Row row = effect.row;
  if (effect.shared && Gain(row) != Gain(Row::FIRE) && ReadsFireTexture(context)) row = Row::FIRE;
  const vfx_patch::Constants wanted = {.gain = Gain(row), .limit = (hdr ? 65504.f : 1.f)};
  if (wanted.gain == 1.f && (!effect.opened_clamp || !hdr)) return {};

  const std::unique_lock lock(mutex);
  ComPtr<ID3D11Device> native;
  context->GetDevice(native.GetAddressOf());
  if (native != device) {
    device = native;
    constants = {};
    for (auto& [hash, entry] : effects) {
      entry.patched.Reset();
      entry.refused = false;
    }
  }
  if (!effect.patched && !effect.refused) {
    const std::vector<uint8_t> code = vfx_patch::Patch(effect.code, command.matched_shader_hash);
    effect.refused = code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, effect.patched.GetAddressOf()));
    if (effect.refused) {
      renodx::utils::log::w(std::format("[Divinity] VFX Brightness: 0x{:08X} not as expected, it stays the game's.", command.matched_shader_hash));
    }
  }
  auto& buffer = constants[static_cast<size_t>(row)];
  if (!buffer) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(wanted), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = &wanted};
    device->CreateBuffer(&desc, &data, buffer.GetAddressOf());
    written[static_cast<size_t>(row)] = wanted;
  }
  if (!effect.patched || !buffer) return {};
  if (auto& last = written[static_cast<size_t>(row)]; last.gain != wanted.gain || last.limit != wanted.limit) {
    context->UpdateSubresource(buffer.Get(), 0, nullptr, &wanted, 0, 0);
    last = wanted;
  }
  // b9 stays bound: no shader of the game reads it.
  context->PSGetShader(game_shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
  context->PSSetShader(effect.patched.Get(), nullptr, 0);
  context->PSSetConstantBuffers(vfx_patch::CONSTANTS_SLOT, 1, buffer.GetAddressOf());
  return {.finalize_callback = [](Context& post, const void*) {
    auto* post_context = reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&post_context);
    post_context->PSSetShader(game_shader.Get(), nullptr, 0);
    game_shader.Reset();
  }};
};

inline void OnDestroyDevice(reshade::api::device* destroyed) {
  auto* native = reinterpret_cast<ID3D11Device*>(destroyed->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(mutex);
  if (native != device.Get()) return;
  device.Reset();
  constants = {};
  for (auto& [hash, effect] : effects) effect.patched.Reset();
}

}  // namespace internal

// Each present: the opened clamps and Marker & Target Circle Brightness belong to the HDR modes.
inline void Update(bool hdr_mode) {
  internal::hdr = hdr_mode;
}

// Before the game makes its shaders.
inline void Install() {
  const auto add = [](Row row, std::span<const uint32_t> shaders) {
    for (const uint32_t hash : shaders) {
      internal::effects[hash] = {
          .row = row,
          .opened_clamp = std::ranges::find(vfx_patch::OPENED_CLAMPS, hash, &vfx_patch::OpenedClamp::hash) != vfx_patch::OPENED_CLAMPS.end(),
          .shared = std::ranges::find(vfx_rows::SHARED_SHADERS, hash) != vfx_rows::SHARED_SHADERS.end(),
      };
      renodx::utils::command_action::Register(internal::OnEffectDraw, {
                                                                          .shader_hash = hash,
                                                                          .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW
                                                                                           | renodx::utils::command_action::COMMAND_TYPE_INDIRECT,
                                                                      });
    }
  };
  add(Row::FIRE, vfx_rows::FIRE_SHADERS);
  add(Row::GLOW, vfx_rows::GLOW_SHADERS);
  add(Row::SPELLS, vfx_rows::SPELLS_SHADERS);
  add(Row::SMOKE, vfx_rows::SMOKE_SHADERS);
  add(Row::BLOOD, vfx_rows::BLOOD_SHADERS);
  add(Row::SKY, vfx_rows::SKY_SHADERS);
  add(Row::MARKERS, vfx_rows::MARKERS_SHADERS);
  add(Row::PLAYER_LIGHT, vfx_rows::PLAYER_LIGHT_SHADERS);
  add(Row::LOCAL_LIGHT, vfx_rows::LOCAL_LIGHT_SHADERS);
  renodx::utils::pipeline::RegisterOnInitCallback(internal::OnInitPipeline);
  reshade::register_event<reshade::addon_event::init_resource>(internal::OnInitResource);
  reshade::register_event<reshade::addon_event::destroy_resource>(internal::OnDestroyResource);
  reshade::register_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_resource>(internal::OnDestroyResource);
  reshade::unregister_event<reshade::addon_event::init_resource>(internal::OnInitResource);
  renodx::utils::pipeline::UnregisterOnInitCallback(internal::OnInitPipeline);
  renodx::utils::command_action::Unregister(internal::OnEffectDraw);
}

}  // namespace divinity::vfx_draws
