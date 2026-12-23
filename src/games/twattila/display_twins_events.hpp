/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <span>
#include <type_traits>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/resource.hpp"
#include "../../utils/state.hpp"
#include "./display_twins.hpp"

// display_twins.hpp in an add-on: the game's textures behind RenoDX's clones of them, and the events the twins follow.
namespace twattila::display_twins {

// The add-on's one set. `watching`: this frame's twins are in use, or their place is still to come.
struct Host {
  Twins* twins = nullptr;
  std::mutex* mutex = nullptr;
  const std::atomic_bool* watching = nullptr;
};

namespace internal {
static Host host;
}  // namespace internal

// The game's own texture for RenoDX's clone of it, any other as it is.
inline ID3D11Resource* GameResource(ID3D11Resource* resource) {
  reshade::api::resource game = {0u};
  renodx::utils::resource::GetResourceInfo({reinterpret_cast<uint64_t>(resource)}, [&](const renodx::utils::resource::ResourceInfo& info) {
    if (info.is_clone) game = info.fallback;
  });
  return (game.handle != 0u) ? reinterpret_cast<ID3D11Resource*>(game.handle) : resource;
}

// RenoDX's clone in use for a game's texture, else the texture.
inline ID3D11Resource* CurrentResource(ID3D11Resource* resource) {
  reshade::api::resource clone = {0u};
  renodx::utils::resource::GetResourceInfo({reinterpret_cast<uint64_t>(resource)}, [&](const renodx::utils::resource::ResourceInfo& info) {
    if (info.clone_enabled) clone = info.clone;
  });
  return (clone.handle != 0u) ? reinterpret_cast<ID3D11Resource*>(clone.handle) : resource;
}

// The native context of a command list that draws at once; null for any other.
inline ComPtr<ID3D11DeviceContext1> ImmediateContext(reshade::api::command_list* cmd_list) {
  ComPtr<ID3D11DeviceContext1> context;
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return context;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native != nullptr && native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) native->QueryInterface(IID_PPV_ARGS(context.GetAddressOf()));
  return context;
}

// A draw or a dispatch (command_action's context) for Twins::Swap: its bound shaders and what they declare.
template <typename Context>
Command MakeCommand(Context& context) {
  using Arguments = typename Context::ArgumentType;
  constexpr bool COMPUTE = std::is_same_v<Arguments, renodx::utils::command_action::DispatchArguments>;
  const auto pipeline = [&](reshade::api::pipeline_stage stage) {
    return renodx::utils::state::GetBoundShaderPipeline(context.cmd_list, stage, &context.bound_state_cache).handle;
  };
  const auto hash = [&](reshade::api::pipeline_stage stage) {
    const auto* info = renodx::utils::state::GetBoundPipelineInfo(context.cmd_list, stage, &context.bound_state_cache);
    if (info == nullptr) return 0u;
    for (const auto& details : info->shader_details) {
      if (details.stage == stage) return details.shader_hash;
    }
    return 0u;
  };
  constexpr auto MAIN_STAGE = COMPUTE ? reshade::api::pipeline_stage::compute_shader : reshade::api::pipeline_stage::pixel_shader;
  Command command = {.shader = hash(MAIN_STAGE), .pixel = DeclaredBy(pipeline(MAIN_STAGE)), .compute = COMPUTE};
  if constexpr (COMPUTE) {
    command.groups = {&context.arguments.group_count_x, &context.arguments.group_count_y, &context.arguments.group_count_z};
  } else {
    command.vertex = DeclaredBy(pipeline(reshade::api::pipeline_stage::vertex_shader));
    command.vertex_shader = hash(reshade::api::pipeline_stage::vertex_shader);
    if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>) command.vertex_count = &context.arguments.vertex_count;
  }
  return command;
}

// Clears and copies of game textures from the place on, before the resource upgrades take them (their clones).
inline bool OnClearTarget(reshade::api::command_list* cmd_list, reshade::api::resource_view view, const float color[4], uint32_t rect_count,
                          const reshade::api::rect* rects) {
  if (!internal::host.watching->load(std::memory_order_relaxed)) return false;
  const auto context = ImmediateContext(cmd_list);
  if (!context) return false;
  std::vector<D3D11_RECT> boxes;
  for (const auto& rect : std::span(rects, rects != nullptr ? rect_count : 0u)) boxes.push_back({rect.left, rect.top, rect.right, rect.bottom});
  const std::lock_guard lock(*internal::host.mutex);
  internal::host.twins->OnClear(context.Get(), reinterpret_cast<ID3D11RenderTargetView*>(view.handle), color, boxes);
  return false;
}

inline bool OnCopyTexture(reshade::api::command_list* cmd_list, reshade::api::resource source, reshade::api::resource target) {
  if (!internal::host.watching->load(std::memory_order_relaxed)) return false;
  const auto context = ImmediateContext(cmd_list);
  if (!context) return false;
  const std::lock_guard lock(*internal::host.mutex);
  return internal::host.twins->OnCopy(context.Get(), reinterpret_cast<ID3D11Resource*>(source.handle), reinterpret_cast<ID3D11Resource*>(target.handle),
                                      nullptr, 0, 0);
}

inline bool OnCopyTextureBox(reshade::api::command_list* cmd_list, reshade::api::resource source, uint32_t source_subresource,
                             const reshade::api::subresource_box* source_box, reshade::api::resource target, uint32_t target_subresource,
                             const reshade::api::subresource_box* target_box, reshade::api::filter_mode) {
  if (!internal::host.watching->load(std::memory_order_relaxed) || source_subresource != 0 || target_subresource != 0) return false;
  const auto context = ImmediateContext(cmd_list);
  if (!context) return false;
  D3D11_BOX box = {.back = 1};
  if (source_box != nullptr) {
    box = {static_cast<UINT>(source_box->left), static_cast<UINT>(source_box->top), 0, static_cast<UINT>(source_box->right), static_cast<UINT>(source_box->bottom), 1};
  }
  const std::lock_guard lock(*internal::host.mutex);
  return internal::host.twins->OnCopy(context.Get(), reinterpret_cast<ID3D11Resource*>(source.handle), reinterpret_cast<ID3D11Resource*>(target.handle),
                                      (source_box != nullptr ? &box : nullptr), (target_box != nullptr ? static_cast<UINT>(target_box->left) : 0u),
                                      (target_box != nullptr ? static_cast<UINT>(target_box->top) : 0u));
}

// Before the resource upgrades' own events: the game's clears and copies by its own textures, and what its shaders declare.
inline void InstallEvents(const Host& host) {
  internal::host = host;
  reshade::register_event<reshade::addon_event::init_pipeline>(OnInitPipeline);
  reshade::register_event<reshade::addon_event::destroy_pipeline>(OnDestroyPipeline);
  reshade::register_event<reshade::addon_event::clear_render_target_view>(OnClearTarget);
  reshade::register_event<reshade::addon_event::copy_resource>(OnCopyTexture);
  reshade::register_event<reshade::addon_event::copy_texture_region>(OnCopyTextureBox);
}

inline void UninstallEvents() {
  reshade::unregister_event<reshade::addon_event::init_pipeline>(OnInitPipeline);
  reshade::unregister_event<reshade::addon_event::destroy_pipeline>(OnDestroyPipeline);
  reshade::unregister_event<reshade::addon_event::clear_render_target_view>(OnClearTarget);
  reshade::unregister_event<reshade::addon_event::copy_resource>(OnCopyTexture);
  reshade::unregister_event<reshade::addon_event::copy_texture_region>(OnCopyTextureBox);
}

}  // namespace twattila::display_twins
