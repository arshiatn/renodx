/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The add-on's one page writer (hit_texture_pages.hpp) and the game's writes into the textures it holds: what the helper has of
// such a texture goes again, and what was baked from it is out of date.
#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "./hit_texture_pages.hpp"

namespace twattila::hit_textures {

inline PageWriter pages;

namespace internal {

// A deferred context's writes, by its command list, until the immediate context runs it (PageWriter::Written). A list that is
// thrown away leaves its few pointers here until its address comes again.
struct ListWrites {
  std::mutex mutex;
  std::unordered_map<reshade::api::command_list*, std::vector<ID3D11Resource*>> resources;
};
inline ListWrites list_writes;

inline bool IsImmediate(reshade::api::command_list* cmd_list) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
  // A finished command list is no context.
  return native != nullptr && SUCCEEDED(static_cast<IUnknown*>(native)->QueryInterface(IID_PPV_ARGS(context.GetAddressOf())))
         && context->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE;
}

inline void OnWritten(reshade::api::command_list* cmd_list, ID3D11Resource* resource) {
  if (!pages.Holds(resource)) return;
  if (IsImmediate(cmd_list)) {
    pages.Written(resource);
    return;
  }
  const std::scoped_lock lock(list_writes.mutex);
  if (auto& resources = list_writes.resources[cmd_list]; std::ranges::find(resources, resource) == resources.end()) {
    resources.push_back(resource);
  }
}

// A view the game writes through.
inline void OnViewWritten(reshade::api::command_list* cmd_list, reshade::api::resource_view view) {
  if (view.handle == 0) return;
  Microsoft::WRL::ComPtr<ID3D11Resource> resource;
  reinterpret_cast<ID3D11View*>(view.handle)->GetResource(resource.GetAddressOf());
  OnWritten(cmd_list, resource.Get());
}

inline bool OnCopyResource(reshade::api::command_list* cmd_list, reshade::api::resource, reshade::api::resource dest) {
  if (pages.HoldsAny()) OnWritten(cmd_list, reinterpret_cast<ID3D11Resource*>(dest.handle));
  return false;
}
inline bool OnCopyTexture(reshade::api::command_list* cmd_list, reshade::api::resource, uint32_t, const reshade::api::subresource_box*,
                          reshade::api::resource dest, uint32_t, const reshade::api::subresource_box*, reshade::api::filter_mode) {
  return OnCopyResource(cmd_list, {}, dest);
}
inline bool OnUpdateTextureCommand(reshade::api::command_list* cmd_list, const reshade::api::subresource_data&, reshade::api::resource dest,
                                   uint32_t, const reshade::api::subresource_box*) {
  return OnCopyResource(cmd_list, {}, dest);
}
// The immediate context's.
inline bool OnUpdateTexture(reshade::api::device*, const reshade::api::subresource_data&, reshade::api::resource dest, uint32_t,
                            const reshade::api::subresource_box*) {
  if (pages.HoldsAny()) pages.Written(reinterpret_cast<ID3D11Resource*>(dest.handle));
  return false;
}
inline void OnUnmapTexture(reshade::api::device*, reshade::api::resource resource, uint32_t) {
  if (pages.HoldsAny()) pages.Written(reinterpret_cast<ID3D11Resource*>(resource.handle));
}
inline bool OnResolveTexture(reshade::api::command_list* cmd_list, reshade::api::resource, uint32_t, const reshade::api::subresource_box*,
                             reshade::api::resource dest, uint32_t, uint32_t, uint32_t, uint32_t, reshade::api::format) {
  if (pages.HoldsTargets()) OnWritten(cmd_list, reinterpret_cast<ID3D11Resource*>(dest.handle));
  return false;
}
inline bool OnGenerateMips(reshade::api::command_list* cmd_list, reshade::api::resource_view view) {
  if (pages.HoldsTargets()) OnViewWritten(cmd_list, view);
  return false;
}
inline bool OnClearTarget(reshade::api::command_list* cmd_list, reshade::api::resource_view view, const float*, uint32_t, const reshade::api::rect*) {
  return OnGenerateMips(cmd_list, view);
}
inline bool OnClearTargetUint(reshade::api::command_list* cmd_list, reshade::api::resource_view view, const uint32_t*, uint32_t, const reshade::api::rect*) {
  return OnGenerateMips(cmd_list, view);
}
inline void OnBindTargets(reshade::api::command_list* cmd_list, uint32_t count, const reshade::api::resource_view* views, reshade::api::resource_view) {
  if (!pages.HoldsTargets()) return;
  for (const auto view : std::span(views, count)) OnViewWritten(cmd_list, view);
}
inline void OnPushDescriptors(reshade::api::command_list* cmd_list, reshade::api::shader_stage, reshade::api::pipeline_layout, uint32_t,
                              const reshade::api::descriptor_table_update& update) {
  if (update.type != reshade::api::descriptor_type::unordered_access_view || !pages.HoldsTargets()) return;
  for (const auto view : std::span(static_cast<const reshade::api::resource_view*>(update.descriptors), update.count)) OnViewWritten(cmd_list, view);
}
// A deferred context's list finished (into `cmd_list`, the list itself) or run (on `cmd_list`, a context).
inline void OnExecuteList(reshade::api::command_list* cmd_list, reshade::api::command_list* secondary) {
  std::vector<ID3D11Resource*> resources;
  {
    const std::scoped_lock lock(list_writes.mutex);
    const auto found = list_writes.resources.find(secondary);
    if (found == list_writes.resources.end()) return;
    resources = std::move(found->second);
    list_writes.resources.erase(found);
  }
  for (ID3D11Resource* resource : resources) OnWritten(cmd_list, resource);
}

template <bool ON>
void SetEvents() {
  const auto set = []<reshade::addon_event EVENT>(typename reshade::addon_event_traits<EVENT>::decl callback) {
    if constexpr (ON) {
      reshade::register_event<EVENT>(callback);
    } else {
      reshade::unregister_event<EVENT>(callback);
    }
  };
  set.template operator()<reshade::addon_event::copy_resource>(OnCopyResource);
  set.template operator()<reshade::addon_event::copy_texture_region>(OnCopyTexture);
  set.template operator()<reshade::addon_event::update_texture_region>(OnUpdateTexture);
  set.template operator()<reshade::addon_event::update_texture_region_command>(OnUpdateTextureCommand);
  set.template operator()<reshade::addon_event::unmap_texture_region>(OnUnmapTexture);
  set.template operator()<reshade::addon_event::resolve_texture_region>(OnResolveTexture);
  set.template operator()<reshade::addon_event::generate_mipmaps>(OnGenerateMips);
  set.template operator()<reshade::addon_event::clear_render_target_view>(OnClearTarget);
  set.template operator()<reshade::addon_event::clear_unordered_access_view_float>(OnClearTarget);
  set.template operator()<reshade::addon_event::clear_unordered_access_view_uint>(OnClearTargetUint);
  set.template operator()<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnBindTargets);
  set.template operator()<reshade::addon_event::push_descriptors>(OnPushDescriptors);
  set.template operator()<reshade::addon_event::execute_secondary_command_list>(OnExecuteList);
}

}  // namespace internal

// With the scene (rt_core.hpp InstallScene); off before the bridge's Shutdown.
inline void Install() {
  internal::SetEvents<true>();
  dlaa_bridge::fill_trace.store([] { pages.Fill(); });
}
inline void Uninstall() {
  internal::SetEvents<false>();
  dlaa_bridge::fill_trace.store(nullptr);
  pages.Reset();
}

}  // namespace twattila::hit_textures
