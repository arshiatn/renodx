/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./compute_bindings.hpp"
#include "./output_bindings.hpp"
#include "./pass_timing.hpp"

// VFX Brightness: which slices of the lit particles' texture array are the sparks' sheet and which the haze's (effect_sheets.hlsli),
// as constants at the pixel stage's b7 for each of their draws (vfx_slider.hlsli). One small compute pass before the draw that reads
// them, at an array's first draw and after each write of the game into it; the answer stays on the card.
// [NV: RTX Remix a437ee8 keeps a picture's hash until its content is written again (d3d9_common_texture.cpp:661-664,
// d3d9_device.cpp:4639-4656) and puts off a picture whose data is not there yet (:670-673): here an empty slice is on no list.]
// b7 is empty between draws: Fog Strength's draws read an empty b7 as the game's own fog. Who binds it takes it off in the same
// draw's finalize callback.
namespace twattila::effect_sheets {

namespace internal {

using Microsoft::WRL::ComPtr;

constexpr UINT SLOT = 7;
constexpr UINT LIST_BYTES = 512;  // 2048 slices, a bit each, for the sparks' sheet and for the haze's
// On a view of an array: the number of the answer made from it. The view's, not the array's: slices count from the view's first.
constexpr GUID READ_SHEETS = {0x7B0E64D1, 0x2C95, 0x4F1A, {0xB3, 0x58, 0x61, 0xD4, 0x0F, 0x9A, 0x27, 0xC6}};

// Only on the thread of the game's draws (the immediate context's).
struct State {
  ComPtr<ID3D11Device> device;
  bool failed = false;
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11Buffer> found;
  ComPtr<ID3D11UnorderedAccessView> found_view;
  ComPtr<ID3D11Buffer> constants;
  uint32_t answers = 0;  // counted on over devices
};
static State state;
static bool (*sliders_differ)() = nullptr;

// The array the last answer is of, as ReShade's events name it (never followed), and whether the game wrote into it since.
static std::atomic<const void*> read_array = nullptr;
static std::atomic_bool written = false;
// The immediate context's command list, once seen: its writes need no QueryInterface.
static std::atomic<const reshade::api::command_list*> draws_on = nullptr;

// A deferred context's writes, by its command list, until the immediate context runs it. All of them: which array will be read is
// not known while a list is recorded.
struct ListWrites {
  std::mutex mutex;
  std::unordered_map<const reshade::api::command_list*, std::vector<const void*>> resources;
};
static ListWrites list_writes;

// The game's immediate context behind a D3D11 command list; null: another (a finished command list is no context).
inline ComPtr<ID3D11DeviceContext> ImmediateContext(reshade::api::command_list* cmd_list) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  ComPtr<ID3D11DeviceContext> context;
  if (native == nullptr || FAILED(static_cast<IUnknown*>(native)->QueryInterface(IID_PPV_ARGS(context.GetAddressOf())))
      || context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
    return nullptr;
  }
  return context;
}

// The lists of the array behind `pictures`, a lit particle draw's view. Null: they could not be made.
inline ID3D11Buffer* Sheets(ID3D11DeviceContext* native, ID3D11ShaderResourceView* pictures) {
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (state.device != device) {
    // Counted on: no view of before stands for the new, still empty lists.
    state = {.device = device, .answers = state.answers + 1};
    const D3D11_BUFFER_DESC found = {
        .ByteWidth = LIST_BYTES,
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
    };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC found_view = {
        .Format = DXGI_FORMAT_R32_TYPELESS,
        .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
        .Buffer = {.NumElements = LIST_BYTES / 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW},
    };
    const D3D11_BUFFER_DESC constants = {
        .ByteWidth = LIST_BYTES,
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    state.failed = FAILED(device->CreateComputeShader(__effect_sheets.data(), __effect_sheets.size(), nullptr, state.shader.GetAddressOf()))
                   || FAILED(device->CreateBuffer(&found, nullptr, state.found.GetAddressOf()))
                   || FAILED(device->CreateUnorderedAccessView(state.found.Get(), &found_view, state.found_view.GetAddressOf()))
                   || FAILED(device->CreateBuffer(&constants, nullptr, state.constants.GetAddressOf()));
    if (state.failed) {
      renodx::utils::log::w("[Total War] VFX Brightness: could not sort the effects' pictures: every effect follows the slider of fire and smoke.");
    }
  }
  if (state.failed) return nullptr;
  uint32_t answer = 0;
  UINT bytes = sizeof(answer);
  const bool asked = SUCCEEDED(pictures->GetPrivateData(READ_SHEETS, &bytes, &answer));
  if (!written.exchange(false, std::memory_order_relaxed) && asked && answer == state.answers) return state.constants.Get();
  {
    const PredicateOff predicate_off(native);  // it would skip the copy too
    {
      const ComputeBindings<1, 0> game(native);
      native->CSSetShader(state.shader.Get(), nullptr, 0);
      native->CSSetShaderResources(0, 1, &pictures);
      native->CSSetUnorderedAccessViews(0, 1, state.found_view.GetAddressOf(), nullptr);
      const pass_timing::OwnPass mark(native, "effect_sheets", pass_timing::Stage::COMPUTE);
      native->Dispatch(1, 1, 1);
    }
    native->CopyResource(state.constants.Get(), state.found.Get());
  }
  ++state.answers;
  pictures->SetPrivateData(READ_SHEETS, sizeof(state.answers), &state.answers);
  ComPtr<ID3D11Resource> array;
  pictures->GetResource(array.GetAddressOf());
  read_array.store(array.Get(), std::memory_order_relaxed);
  return state.constants.Get();
}

// A lit particle draw (T: a row of Install's shaders).
constexpr auto OnParticleDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!sliders_differ()) return {};
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  const auto native = ImmediateContext(command.cmd_list);
  if (!native) return {};
  draws_on.store(command.cmd_list, std::memory_order_relaxed);
  ComPtr<ID3D11ShaderResourceView> pictures;
  native->PSGetShaderResources(command.template GetCallbackData<T>().diffuse, 1, pictures.GetAddressOf());
  if (!pictures) return {};
  ID3D11Buffer* const sheets = Sheets(native.Get(), pictures.Get());
  if (sheets == nullptr) return {};
  native->PSSetConstantBuffers(SLOT, 1, &sheets);
  // Off again behind every post callback (Particle Resolution draws the particles a second time there), also when a later hook
  // leaves the draw out.
  return {.finalize_callback = [](Context& drawn, const void*) {
    ID3D11Buffer* const none = nullptr;
    if (const auto drawn_native = ImmediateContext(drawn.cmd_list)) {
      drawn_native->PSSetConstantBuffers(SLOT, 1, &none);
    }
  }};
};

// The game's write into `dest`: into the array the last answer is of, that answer is out of date.
inline void OnWritten(reshade::api::command_list* cmd_list, const void* dest) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  if (cmd_list == draws_on.load(std::memory_order_relaxed) || ImmediateContext(cmd_list)) {
    draws_on.store(cmd_list, std::memory_order_relaxed);
    if (dest == read_array.load(std::memory_order_relaxed)) {
      written.store(true, std::memory_order_relaxed);
    }
    return;
  }
  const std::scoped_lock lock(list_writes.mutex);
  if (auto& resources = list_writes.resources[cmd_list]; std::ranges::find(resources, dest) == resources.end()) {
    resources.push_back(dest);
  }
}

inline bool OnCopyResource(reshade::api::command_list* cmd_list, reshade::api::resource, reshade::api::resource dest) {
  OnWritten(cmd_list, reinterpret_cast<const void*>(dest.handle));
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
  if (reinterpret_cast<const void*>(dest.handle) == read_array.load(std::memory_order_relaxed)) {
    written.store(true, std::memory_order_relaxed);
  }
  return false;
}
// A deferred context's list finished (into `cmd_list`, the list itself) or run (on `cmd_list`, a context).
inline void OnExecuteList(reshade::api::command_list* cmd_list, reshade::api::command_list* secondary) {
  std::vector<const void*> resources;
  {
    const std::scoped_lock lock(list_writes.mutex);
    const auto found = list_writes.resources.find(secondary);
    if (found == list_writes.resources.end()) return;
    resources = std::move(found->second);
    list_writes.resources.erase(found);
  }
  for (const void* resource : resources) OnWritten(cmd_list, resource);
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
  set.template operator()<reshade::addon_event::execute_secondary_command_list>(OnExecuteList);
}

}  // namespace internal

// The lit particles' pixel shaders (static; `hash`, `diffuse`: the slot of their texture array), kept while installed. `differ`:
// whether the sliders are apart, else no draw needs the lists.
template <typename T, size_t N>
void Install(std::span<const T, N> shaders, bool (*differ)()) {
  internal::sliders_differ = differ;
  internal::SetEvents<true>();
  for (const T& shader : shaders) {
    renodx::utils::command_action::Register(
        internal::OnParticleDraw, {.shader_hash = shader.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &shader);
  }
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(internal::OnParticleDraw);
  internal::SetEvents<false>();
  internal::state = {};
}

// The game's device is going away: the add-on's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (internal::state.device.Get() != native) return;
  internal::state = {.answers = internal::state.answers};
  internal::read_array.store(nullptr, std::memory_order_relaxed);
  internal::draws_on.store(nullptr, std::memory_order_relaxed);
  const std::scoped_lock lock(internal::list_writes.mutex);
  internal::list_writes.resources.clear();
}

}  // namespace twattila::effect_sheets
