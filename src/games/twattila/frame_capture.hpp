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
#include <cstring>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/log.hpp"
#include "../../utils/resource.hpp"

// Frame capture: the game copies its frame into an 8-bit texture (Divinity 1's save thumbnails; the 64-bit Attila
// loader's test pictures, R-2267: a staging texture of the picture's desc, read on the CPU). With RenoDX the frame is
// its RGBA16F clone, and utils::resource::upgrade drops a copy between unequal formats: OnCopyResource returns true
// without copying, OnCopyTextureRegion lets the game's copy run from the 8-bit original, which holds no frame. The 8-bit
// texture stayed black. Here the frame is drawn into an 8-bit render target of the destination's format family
// (frame_capture.hlsli) and the game's copy is done from that.
// Order: ReShade runs every copy_resource / copy_texture_region callback in registration order and skips the game's copy
// when any returned true (addon_manager.hpp invoke_addon_event, its bool form), so this runs whatever resource_upgrade
// answers. Installed before swapchain::Use, it also runs before resource_upgrade's own (registered there) when this
// add-on handles the shared events. Without such a copy: the two resources looked up per copy, no GPU work.
namespace twattila::frame_capture {

namespace internal {

using Microsoft::WRL::ComPtr;

// The 8-bit colour families the frame is drawn into.
constexpr std::array EIGHT_BIT_FAMILIES = {
    reshade::api::format::r8g8b8a8_typeless,
    reshade::api::format::b8g8r8a8_typeless,
    reshade::api::format::b8g8r8x8_typeless,
};
// Mismatched copies left alone are logged once each, up to this many.
constexpr size_t LOGGED_SKIPS_MAX = 32;

// What utils::resource knows of a texture: the game's format, and the resource holding its data with its format
// (RenoDX's clone when on).
struct Info {
  reshade::api::resource actual = {0u};
  reshade::api::format original = reshade::api::format::unknown;
  reshade::api::format format = reshade::api::format::unknown;
  bool swap_chain = false;
};

// The draw's objects, on the game's device.
struct Pass {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11Texture2D> target;  // the 8-bit frame
  ComPtr<ID3D11RenderTargetView> target_view;
  D3D11_TEXTURE2D_DESC target_desc = {};
  ComPtr<ID3D11Texture2D> source;  // a copy of the frame when it can't be sampled
  D3D11_TEXTURE2D_DESC source_desc = {};
};

struct Runtime {
  std::shared_mutex mutex;
  std::span<const uint8_t> vertex_code;  // the host's (Install), kept while installed
  std::span<const uint8_t> pixel_code;
  Pass pass;
  std::vector<std::string> logged_skips;
  bool logged_copy = false;
  bool logged_failure = false;
};

static Runtime runtime;

// The game's copy when utils::resource::upgrade can't do it. True: done here (ReShade skips the game's).
inline bool Copy(reshade::api::command_list* cmd_list, reshade::api::resource source, uint32_t source_subresource,
                 const reshade::api::subresource_box* source_box, reshade::api::resource dest, uint32_t dest_subresource,
                 const reshade::api::subresource_box* dest_box, bool region) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return false;
  const auto info_of = [](reshade::api::resource resource, Info* info) {
    bool texture = false;
    renodx::utils::resource::GetResourceInfo(resource, [&](const renodx::utils::resource::ResourceInfo& known) {
      const bool cloned = known.clone_enabled && known.clone.handle != 0u;
      const auto& desc = (cloned ? known.clone_desc : known.desc);
      texture = desc.type == reshade::api::resource_type::texture_2d;
      info->actual = (cloned ? known.clone : resource);
      info->original = (known.upgraded ? known.fallback_desc.texture.format : known.desc.texture.format);
      info->format = desc.texture.format;
      info->swap_chain = known.is_swap_chain;
    });
    return texture && info->actual.handle != 0u;
  };
  Info from = {};
  Info to = {};
  if (!info_of(source, &from) || !info_of(dest, &to)) return false;
  if (from.format == to.format) return false;  // utils copies it

  auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  auto* from_resource = reinterpret_cast<ID3D11Resource*>(from.actual.handle);
  auto* to_resource = reinterpret_cast<ID3D11Resource*>(to.actual.handle);
  const reshade::api::format family = reshade::api::format_to_typeless(to.format);
  // Only into a game's 8-bit texture; other copies (the picture into the swap chain buffer) are the host's or utils'.
  if (to.format != to.original || std::ranges::find(EIGHT_BIT_FAMILIES, family) == EIGHT_BIT_FAMILIES.end()) return false;

  if (reshade::api::format_to_typeless(from.format) == family) {
    // The same family, another type: D3D11 copies it, utils copies equal formats only (its region copy lets the
    // game's run).
    if (region) return false;
    context->CopyResource(to_resource, from_resource);
    return true;
  }

  // The upgraded swap chain buffer, or an upgraded texture that was 8-bit like the destination.
  if ((!from.swap_chain && reshade::api::format_to_typeless(from.original) != family) || source_subresource != 0u) {
    const std::string text = std::format("frame_capture: left a {}copy ({}format {}, game {} -> format {}, game {})", (region ? "region " : ""),
                                         (from.swap_chain ? "back buffer, " : ""), static_cast<uint32_t>(from.format),
                                         static_cast<uint32_t>(from.original), static_cast<uint32_t>(to.format),
                                         static_cast<uint32_t>(to.original));
    {
      const std::unique_lock lock(runtime.mutex);
      if (runtime.logged_skips.size() >= LOGGED_SKIPS_MAX || std::ranges::find(runtime.logged_skips, text) != runtime.logged_skips.end()) {
        return false;
      }
      runtime.logged_skips.push_back(text);
    }
    renodx::utils::log::i(text);
    return false;
  }

  const char* kind = (from.swap_chain ? "back buffer" : "upgraded texture");
  const std::string formats = std::format("format {} -> {}", static_cast<uint32_t>(from.format), static_cast<uint32_t>(to.format));
  const std::unique_lock lock(runtime.mutex);
  const auto fail = [&] {
    if (!std::exchange(runtime.logged_failure, true)) {
      renodx::utils::log::w("frame_capture: copy failed (", kind, ", ", formats, ")");
    }
    return false;
  };
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  auto& pass = runtime.pass;
  if (pass.device != device) {
    pass = {.device = device};
  }
  if (!pass.vertex_shader
      && FAILED(device->CreateVertexShader(runtime.vertex_code.data(), runtime.vertex_code.size(), nullptr, pass.vertex_shader.ReleaseAndGetAddressOf()))) {
    return fail();
  }
  if (!pass.pixel_shader
      && FAILED(device->CreatePixelShader(runtime.pixel_code.data(), runtime.pixel_code.size(), nullptr, pass.pixel_shader.ReleaseAndGetAddressOf()))) {
    return fail();
  }

  auto* frame = static_cast<ID3D11Texture2D*>(from_resource);
  D3D11_TEXTURE2D_DESC frame_desc = {};
  frame->GetDesc(&frame_desc);
  // The target mirrors the frame's one subresource.
  if (frame_desc.SampleDesc.Count != 1 || frame_desc.ArraySize != 1 || frame_desc.MipLevels != 1) return fail();

  // Something to sample.
  ID3D11Texture2D* readable = frame;
  if ((frame_desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0u) {
    D3D11_TEXTURE2D_DESC copy_desc = frame_desc;
    copy_desc.Usage = D3D11_USAGE_DEFAULT;
    copy_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    copy_desc.CPUAccessFlags = 0;
    copy_desc.MiscFlags = 0;
    if (!pass.source || std::memcmp(&pass.source_desc, &copy_desc, sizeof(copy_desc)) != 0) {
      pass.source.Reset();
      if (FAILED(device->CreateTexture2D(&copy_desc, nullptr, pass.source.GetAddressOf()))) return fail();
      pass.source_desc = copy_desc;
    }
    context->CopyResource(pass.source.Get(), frame);
    readable = pass.source.Get();
  }
  const D3D11_SHADER_RESOURCE_VIEW_DESC frame_view_desc = {
      .Format = static_cast<DXGI_FORMAT>(reshade::api::format_to_default_typed(
          reshade::api::format_to_typeless(static_cast<reshade::api::format>(frame_desc.Format)), 0)),
      .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
      .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1},
  };
  ComPtr<ID3D11ShaderResourceView> frame_view;
  if (FAILED(device->CreateShaderResourceView(readable, &frame_view_desc, frame_view.GetAddressOf()))) return fail();

  const D3D11_TEXTURE2D_DESC target_desc = {
      .Width = frame_desc.Width,
      .Height = frame_desc.Height,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = static_cast<DXGI_FORMAT>(family),
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_RENDER_TARGET,
  };
  if (!pass.target || std::memcmp(&pass.target_desc, &target_desc, sizeof(target_desc)) != 0) {
    pass.target_view.Reset();
    pass.target.Reset();
    // A plain (not sRGB) view: the bits the game's 8-bit frame held.
    const D3D11_RENDER_TARGET_VIEW_DESC target_view_desc = {
        .Format = static_cast<DXGI_FORMAT>(reshade::api::format_to_default_typed(family, 0)),
        .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
    };
    if (FAILED(device->CreateTexture2D(&target_desc, nullptr, pass.target.GetAddressOf()))
        || FAILED(device->CreateRenderTargetView(pass.target.Get(), &target_view_desc, pass.target_view.GetAddressOf()))) {
      pass.target_view.Reset();
      pass.target.Reset();
      return fail();
    }
    pass.target_desc = target_desc;
  }

  // The game's state the draw changes, put back after it.
  ComPtr<ID3D11InputLayout> game_layout;
  context->IAGetInputLayout(game_layout.GetAddressOf());
  D3D11_PRIMITIVE_TOPOLOGY game_topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  context->IAGetPrimitiveTopology(&game_topology);
  ComPtr<ID3D11VertexShader> game_vertex_shader;
  context->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11HullShader> game_hull_shader;
  context->HSGetShader(game_hull_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11DomainShader> game_domain_shader;
  context->DSGetShader(game_domain_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11GeometryShader> game_geometry_shader;
  context->GSGetShader(game_geometry_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11PixelShader> game_pixel_shader;
  context->PSGetShader(game_pixel_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11ShaderResourceView> game_view;
  context->PSGetShaderResources(0, 1, game_view.GetAddressOf());
  ComPtr<ID3D11RasterizerState> game_rasterizer;
  context->RSGetState(game_rasterizer.GetAddressOf());
  std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_viewports = {};
  auto game_viewport_count = static_cast<UINT>(game_viewports.size());
  context->RSGetViewports(&game_viewport_count, game_viewports.data());
  ComPtr<ID3D11BlendState> game_blend;
  std::array<FLOAT, 4> game_blend_factor = {};
  UINT game_sample_mask = 0;
  context->OMGetBlendState(game_blend.GetAddressOf(), game_blend_factor.data(), &game_sample_mask);
  ComPtr<ID3D11DepthStencilState> game_depth_state;
  UINT game_stencil_ref = 0;
  context->OMGetDepthStencilState(game_depth_state.GetAddressOf(), &game_stencil_ref);
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_target_pointers = {};
  ComPtr<ID3D11DepthStencilView> game_depth;
  context->OMGetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(), game_depth.GetAddressOf());
  UINT game_target_count = 0;
  for (size_t index = 0; index < game_targets.size(); ++index) {
    game_targets[index].Attach(game_target_pointers[index]);
    if (game_target_pointers[index] != nullptr) game_target_count = static_cast<UINT>(index + 1);
  }

  ID3D11RenderTargetView* target_view = pass.target_view.Get();
  context->OMSetRenderTargets(1, &target_view, nullptr);  // first: the frame may be bound as a target
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
  context->OMSetDepthStencilState(nullptr, 0);
  context->RSSetState(nullptr);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(frame_desc.Width), .Height = static_cast<float>(frame_desc.Height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(pass.vertex_shader.Get(), nullptr, 0);
  context->HSSetShader(nullptr, nullptr, 0);
  context->DSSetShader(nullptr, nullptr, 0);
  context->GSSetShader(nullptr, nullptr, 0);
  context->PSSetShader(pass.pixel_shader.Get(), nullptr, 0);
  ID3D11ShaderResourceView* frame_view_pointer = frame_view.Get();
  context->PSSetShaderResources(0, 1, &frame_view_pointer);
  context->Draw(3, 0);

  ID3D11ShaderResourceView* no_view = nullptr;
  context->PSSetShaderResources(0, 1, &no_view);  // the frame may be a target again
  // Only the slots the game had bound: a longer list would unbind its UAVs past them.
  context->OMSetRenderTargets(game_target_count, game_target_pointers.data(), game_depth.Get());
  context->OMSetBlendState(game_blend.Get(), game_blend_factor.data(), game_sample_mask);
  context->OMSetDepthStencilState(game_depth_state.Get(), game_stencil_ref);
  context->RSSetState(game_rasterizer.Get());
  context->RSSetViewports(game_viewport_count, game_viewports.data());
  context->IASetInputLayout(game_layout.Get());
  context->IASetPrimitiveTopology(game_topology);
  context->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
  context->HSSetShader(game_hull_shader.Get(), nullptr, 0);
  context->DSSetShader(game_domain_shader.Get(), nullptr, 0);
  context->GSSetShader(game_geometry_shader.Get(), nullptr, 0);
  context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
  ID3D11ShaderResourceView* game_view_pointer = game_view.Get();
  context->PSSetShaderResources(0, 1, &game_view_pointer);

  if (region) {
    context->CopySubresourceRegion(to_resource, dest_subresource, (dest_box != nullptr ? dest_box->left : 0u),
                                   (dest_box != nullptr ? dest_box->top : 0u), (dest_box != nullptr ? dest_box->front : 0u),
                                   pass.target.Get(), 0u, reinterpret_cast<const D3D11_BOX*>(source_box));
  } else {
    context->CopyResource(to_resource, pass.target.Get());
  }
  if (!std::exchange(runtime.logged_copy, true)) {
    renodx::utils::log::i("frame_capture: 16-bit frame copied into an 8-bit texture (", kind, ", ", formats, ")");
  }
  return true;
}

inline bool OnCopyResource(reshade::api::command_list* cmd_list, reshade::api::resource source, reshade::api::resource dest) {
  return Copy(cmd_list, source, 0u, nullptr, dest, 0u, nullptr, false);
}

inline bool OnCopyTextureRegion(reshade::api::command_list* cmd_list, reshade::api::resource source, uint32_t source_subresource,
                                const reshade::api::subresource_box* source_box, reshade::api::resource dest, uint32_t dest_subresource,
                                const reshade::api::subresource_box* dest_box, reshade::api::filter_mode /*filter*/) {
  return Copy(cmd_list, source, source_subresource, source_box, dest, dest_subresource, dest_box, true);
}

inline void OnDestroyDevice(reshade::api::device* device) {
  const std::unique_lock lock(runtime.mutex);
  if (reinterpret_cast<uintptr_t>(runtime.pass.device.Get()) == device->get_native()) {
    runtime.pass = {};
  }
}

}  // namespace internal

// The host's full-screen vertex shader (its swap chain proxy's: SV_POSITION, TEXCOORD0) and its frame_capture.ps_5_0
// (frame_capture.hlsli), kept while installed. Before or after the host's swapchain::Use: see the order above.
inline void Install(std::span<const uint8_t> vertex_code, std::span<const uint8_t> pixel_code) {
  {
    const std::unique_lock lock(internal::runtime.mutex);
    internal::runtime.vertex_code = vertex_code;
    internal::runtime.pixel_code = pixel_code;
  }
  reshade::register_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  reshade::register_event<reshade::addon_event::copy_texture_region>(internal::OnCopyTextureRegion);
  reshade::register_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  reshade::unregister_event<reshade::addon_event::copy_texture_region>(internal::OnCopyTextureRegion);
  reshade::unregister_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.pass = {};
  internal::runtime.vertex_code = {};
  internal::runtime.pixel_code = {};
  internal::runtime.logged_skips.clear();
  internal::runtime.logged_copy = false;
  internal::runtime.logged_failure = false;
}

}  // namespace twattila::frame_capture
