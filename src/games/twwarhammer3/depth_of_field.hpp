/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <shared_mutex>
#include <span>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../talesofarise_dlss/native_state.hpp"

// The game's depth of field without its noise: dofbg00 (C7EBC4DD, the background) and dof00 (6307144B, the foreground and the blur
// behind the interface) take the exact mean of the disc the game fills with 29 and 30 random taps (twattila/disc_blur.hlsli). From 4
// pixels of radius on they read a table of running sums, filled here before each of the two dispatches (twattila/disc_table.hlsli),
// and only where a disc is that wide (dof_any). Whatever is missing for it: the game's own shader runs.
namespace twwarhammer3::depth_of_field {

namespace internal {

using Microsoft::WRL::ComPtr;

constexpr UINT TABLE_SLOT = 3;   // dof_radius.hlsli's t_table and, one further, t_kept
constexpr UINT DISC_BLOCK = 32;  // disc_blur.hlsli, disc_table.hlsli
constexpr UINT DISC_COLUMNS = DISC_BLOCK + 1;
constexpr UINT DISC_ROWS = 16;

struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11ComputeShader> any;
  ComPtr<ID3D11ComputeShader> table_fill;
  ComPtr<ID3D11SamplerState> linear_sampler;
  ComPtr<ID3D11Buffer> injection;
  ComPtr<ID3D11Buffer> pass_constants;  // dof_any's and disc_table's b1, one after the other
  ComPtr<ID3D11Buffer> arguments;       // disc_table's group counts
  ComPtr<ID3D11UnorderedAccessView> arguments_view;
  std::array<UINT, 2> table_size = {};  // grows only: its readers don't need its size
  ComPtr<ID3D11ShaderResourceView> table_srv;
  ComPtr<ID3D11UnorderedAccessView> table_uav;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> game_slots;  // what the game had from TABLE_SLOT on, until the dispatch is done
  ComPtr<ID3D11Buffer> kernel_copy;                  // the game's constants for the log's line, from register kernel_first on
  UINT kernel_first = 0;
  bool failed = false;
};

struct State {
  std::shared_mutex mutex;
  Objects objects;
  bool logged = false;
  bool refusal_logged = false;
};
static State state;

// This thread's dispatch takes our shader (on_draw decides, on_replace and on_drawn follow on the same thread).
static thread_local bool table_bound = false;

}  // namespace internal

// on_draw of both blurs. `injection`: shader_injection's bytes (it is pushed only after on_draw), `injection_slot` shared.h's register.
// `kept`: dof_keep's texture of this frame while they stand behind the upscaler (dof_input_share_x above 0); else null, never read.
inline bool OnDispatch(ID3D11DeviceContext* native, std::span<const std::byte> injection, UINT injection_slot, std::array<float, 2> render_scale,
                       ID3D11ShaderResourceView* kept = nullptr) {
  using namespace internal;
  table_bound = false;
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return true;
  ComPtr<ID3D11DeviceContext1> context1;
  if (FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return true;

  std::array<ComPtr<ID3D11ShaderResourceView>, 3> views;  // the picture, the blur's size, the interface's
  native->CSGetShaderResources(0, 1, views[0].GetAddressOf());
  native->CSGetShaderResources(1, 1, views[1].GetAddressOf());
  native->CSGetShaderResources(2, 1, views[2].GetAddressOf());
  ComPtr<ID3D11SamplerState> blur_size_sampler;
  native->CSGetSamplers(0, 1, blur_size_sampler.GetAddressOf());
  ComPtr<ID3D11UnorderedAccessView> output_view;
  native->CSGetUnorderedAccessViews(0, 1, output_view.GetAddressOf());
  talesofarise::dlss::ConstantBinding kernel;
  context1->CSGetConstantBuffers1(0, 1, kernel.buffer.GetAddressOf(), &kernel.first, &kernel.count);

  const auto texture_of = [](ID3D11View* view) {
    ComPtr<ID3D11Resource> resource;
    ComPtr<ID3D11Texture2D> texture;
    if (view != nullptr) view->GetResource(resource.GetAddressOf());
    if (resource) resource.As(&texture);
    return texture;
  };
  const ComPtr<ID3D11Texture2D> picture = texture_of(views[0].Get());
  const ComPtr<ID3D11Texture2D> output = texture_of(output_view.Get());
  D3D11_SHADER_RESOURCE_VIEW_DESC picture_view_desc = {};
  if (picture) views[0]->GetDesc(&picture_view_desc);
  D3D11_TEXTURE2D_DESC picture_desc = {};
  if (picture) picture->GetDesc(&picture_desc);
  D3D11_TEXTURE2D_DESC output_desc = {};
  if (output) output->GetDesc(&output_desc);

  const std::unique_lock lock(state.mutex);
  const bool expected = picture && output && views[1] && views[2] && blur_size_sampler && kernel.buffer
                        && picture_view_desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D && picture_view_desc.Texture2D.MostDetailedMip == 0
                        && picture_view_desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT
                        && picture_desc.Width == output_desc.Width && picture_desc.Height == output_desc.Height;  // the disc's centre is the output's pixel
  if (!expected) {
    if (!state.refusal_logged) {
      state.refusal_logged = true;
      renodx::utils::log::w(std::format("[Warhammer III] Depth of field: other inputs than expected (picture format {}, {} x {} into {} x {}), the game's own blur runs.",
                                        static_cast<uint32_t>(picture_view_desc.Format), picture_desc.Width, picture_desc.Height, output_desc.Width, output_desc.Height));
    }
    return true;
  }
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  auto& objects = state.objects;
  if (objects.device != device) {
    objects = {.device = device};
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
                                             .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .MaxLOD = D3D11_FLOAT32_MAX};
    const D3D11_BUFFER_DESC injection_desc = {.ByteWidth = (static_cast<UINT>(injection.size()) + 15u) & ~15u, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_BUFFER_DESC arguments_desc = {.ByteWidth = 12,
                                              .Usage = D3D11_USAGE_DEFAULT,
                                              .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                              .MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    const D3D11_UNORDERED_ACCESS_VIEW_DESC arguments_view_desc = {.Format = DXGI_FORMAT_R32_TYPELESS,
                                                                  .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                                  .Buffer = {.NumElements = 3, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    objects.failed = !talesofarise::dlss::MakeContextState(device.Get(), &objects.private_state)
                     || FAILED(device->CreateComputeShader(__dof_any.data(), __dof_any.size(), nullptr, objects.any.GetAddressOf()))
                     || FAILED(device->CreateComputeShader(__disc_table.data(), __disc_table.size(), nullptr, objects.table_fill.GetAddressOf()))
                     || FAILED(device->CreateSamplerState(&sampler_desc, objects.linear_sampler.GetAddressOf()))
                     || FAILED(device->CreateBuffer(&injection_desc, nullptr, objects.injection.GetAddressOf()))
                     || FAILED(device->CreateBuffer(&constants_desc, nullptr, objects.pass_constants.GetAddressOf()))
                     || FAILED(device->CreateBuffer(&arguments_desc, nullptr, objects.arguments.GetAddressOf()))
                     || FAILED(device->CreateUnorderedAccessView(objects.arguments.Get(), &arguments_view_desc, objects.arguments_view.GetAddressOf()));
    if (objects.failed) renodx::utils::log::e("[Warhammer III] Depth of field: the passes without noise could not be made, the game's own blur runs.");
  }
  if (objects.failed) return true;

  // The rendered part in whole pixels, as the shaders take it (HLSL's round: a half goes to the even neighbour).
  const bool scale_known = render_scale[0] > 0.f && render_scale[1] > 0.f;
  const auto rendered = [&](UINT size, float scale) {
    return static_cast<UINT>(std::nearbyint(static_cast<float>(size) * (scale_known ? std::min(scale, 1.f) : 1.f)));
  };
  const std::array<UINT, 2> rect = {rendered(picture_desc.Width, render_scale[0]), rendered(picture_desc.Height, render_scale[1])};
  const auto divide_up = [](UINT value, UINT divisor) { return (value + divisor - 1) / divisor; };
  const UINT groups_x = divide_up(divide_up(rect[0], 2), DISC_BLOCK);
  const UINT groups_y = divide_up(divide_up(rect[1], 2), DISC_ROWS);

  bool new_table = false;
  if (const std::array<UINT, 2> needed = {divide_up(divide_up(picture_desc.Width, 2), DISC_BLOCK) * DISC_COLUMNS, divide_up(picture_desc.Height, 2)};
      needed[0] > objects.table_size[0] || needed[1] > objects.table_size[1]) {
    const std::array<UINT, 2> size = {std::max(needed[0], objects.table_size[0]), std::max(needed[1], objects.table_size[1])};
    const D3D11_TEXTURE2D_DESC desc = {.Width = size[0],
                                       .Height = size[1],
                                       .MipLevels = 1,
                                       .ArraySize = 1,
                                       .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    ComPtr<ID3D11Texture2D> table;
    objects.table_size = {};
    objects.table_srv.Reset();
    objects.table_uav.Reset();
    if (FAILED(device->CreateTexture2D(&desc, nullptr, table.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(table.Get(), nullptr, objects.table_srv.GetAddressOf()))
        || FAILED(device->CreateUnorderedAccessView(table.Get(), nullptr, objects.table_uav.GetAddressOf()))) {
      objects.failed = true;
      renodx::utils::log::e(std::format("[Warhammer III] Depth of field: no memory for its table ({} x {}), the game's own blur runs.", size[0], size[1]));
      return true;
    }
    objects.table_size = size;
    new_table = true;
  }

  if (!state.logged) {
    // The game's constants, read once and never waited for.
    if (objects.kernel_copy) {
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (SUCCEEDED(native->Map(objects.kernel_copy.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
        state.logged = true;
        renodx::utils::log::i(std::format("[Warhammer III] First run: the depth of field without noise (K = {}, {} x {}).",
                                          static_cast<const float*>(mapped.pData)[objects.kernel_first * 4], rect[0], rect[1]));
        native->Unmap(objects.kernel_copy.Get(), 0);
        objects.kernel_copy.Reset();
      }
    } else {
      D3D11_BUFFER_DESC desc = {};
      kernel.buffer->GetDesc(&desc);
      const D3D11_BUFFER_DESC copy_desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      if (SUCCEEDED(device->CreateBuffer(&copy_desc, nullptr, objects.kernel_copy.GetAddressOf()))) {
        objects.kernel_first = kernel.first;
        native->CopyResource(objects.kernel_copy.Get(), kernel.buffer.Get());
      } else {
        state.logged = true;
      }
    }
  }

  {
    const talesofarise::dlss::ContextStateScope scope(context1.Get(), objects.private_state.Get());
    if (new_table) {
      const std::array<float, 4> zero = {};
      context1->ClearUnorderedAccessViewFloat(objects.table_uav.Get(), zero.data());
    }
    const std::array<UINT, 3> group_counts = {0, groups_y, 1};
    context1->UpdateSubresource(objects.arguments.Get(), 0, nullptr, group_counts.data(), 0, 0);
    std::vector<std::byte> whole_registers(injection.begin(), injection.end());
    whole_registers.resize((injection.size() + 15u) & ~size_t{15u});
    context1->UpdateSubresource(objects.injection.Get(), 0, nullptr, whole_registers.data(), 0, 0);

    // dof_any: is any disc wide enough for the table?
    const struct {
      std::array<float, 2> output_size;
      UINT groups_x;
      UINT unused;
    } any_constants = {.output_size = {static_cast<float>(output_desc.Width), static_cast<float>(output_desc.Height)}, .groups_x = groups_x};
    context1->UpdateSubresource(objects.pass_constants.Get(), 0, nullptr, &any_constants, 0, 0);
    context1->CSSetShader(objects.any.Get(), nullptr, 0);
    const std::array<ID3D11ShaderResourceView*, 2> sizes = {views[1].Get(), views[2].Get()};
    context1->CSSetShaderResources(1, static_cast<UINT>(sizes.size()), sizes.data());
    context1->CSSetShaderResources(TABLE_SLOT + 1, 1, &kept);
    context1->CSSetSamplers(0, 1, blur_size_sampler.GetAddressOf());
    context1->CSSetConstantBuffers1(0, 1, kernel.buffer.GetAddressOf(), &kernel.first, &kernel.count);
    context1->CSSetConstantBuffers(1, 1, objects.pass_constants.GetAddressOf());
    context1->CSSetConstantBuffers(injection_slot, 1, objects.injection.GetAddressOf());
    context1->CSSetUnorderedAccessViews(0, 1, objects.arguments_view.GetAddressOf(), nullptr);
    context1->Dispatch(divide_up(rendered(output_desc.Width, render_scale[0]), 32), divide_up(rendered(output_desc.Height, render_scale[1]), 32), 1);

    // disc_table: 0 groups when none is.
    const std::array<float, 4> table_constants = {static_cast<float>(rect[0]), static_cast<float>(rect[1]),
                                                  1.f / static_cast<float>(picture_desc.Width), 1.f / static_cast<float>(picture_desc.Height)};
    context1->UpdateSubresource(objects.pass_constants.Get(), 0, nullptr, table_constants.data(), 0, 0);
    context1->CSSetShader(objects.table_fill.Get(), nullptr, 0);
    context1->CSSetShaderResources(0, 1, views[0].GetAddressOf());
    context1->CSSetSamplers(2, 1, objects.linear_sampler.GetAddressOf());
    context1->CSSetUnorderedAccessViews(0, 1, objects.table_uav.GetAddressOf(), nullptr);
    context1->DispatchIndirect(objects.arguments.Get(), 0);
  }

  std::array<ID3D11ShaderResourceView*, 2> ours = {};
  native->CSGetShaderResources(TABLE_SLOT, static_cast<UINT>(ours.size()), ours.data());
  for (size_t slot = 0; slot < ours.size(); ++slot) objects.game_slots[slot].Attach(ours[slot]);
  ours = {objects.table_srv.Get(), (kept != nullptr ? kept : objects.game_slots[1].Get())};
  native->CSSetShaderResources(TABLE_SLOT, static_cast<UINT>(ours.size()), ours.data());
  table_bound = true;
  return true;
}

// on_replace of both blurs: without its table our shader never runs.
inline bool Replaces(reshade::api::command_list* /*cmd_list*/) { return internal::table_bound; }

// on_drawn of both blurs: the game's own views back at their slots.
inline void OnDispatched(ID3D11DeviceContext* native) {
  using namespace internal;
  if (!table_bound) return;
  table_bound = false;
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(state.mutex);
  const std::array<ID3D11ShaderResourceView*, 2> game = {state.objects.game_slots[0].Get(), state.objects.game_slots[1].Get()};
  native->CSSetShaderResources(TABLE_SLOT, static_cast<UINT>(game.size()), game.data());
  state.objects.game_slots = {};
}

inline void OnDestroyDevice(reshade::api::device* device) {
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.objects.device.Get() == native) internal::state.objects = {};
}

}  // namespace twwarhammer3::depth_of_field
