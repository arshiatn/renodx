/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <shared_mutex>
#include <span>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/log.hpp"
#include "../twattila/rt_core.hpp"

// Modded Auto Exposure (Experimental, off; Attila's rows) in Warhammer and Warhammer II: the game meters its exposure on the
// CPU from compute_luma_stats' minimum / maximum / sum (Warhammer 96BCFCBB, Warhammer II A50883CE: the same instructions;
// ATN's traces: the clear (166E783A / 242CA153), then compute_luma_stats, the buffer copied out after it; one buffer for every
// frame of a device). With the row on, the sum it still holds at the clear (last frame's) is copied into `sum` first, and
// our compute_luma_stats (shaders/autoexposure00) reads it at t1 to cap the metered maximum.
// Exposure Meter Fix (Experimental, off; Warhammer, Warhammer II, Pharaoh, Troy): the add-on's autoexposure00_meter_fix
// (the luma statistics with a barrier after the groupshared set) in the game's place. Modded Auto Exposure's has the barrier too.
// With both rows off the game's own bytes run (R-642): our recompile of them met another minimum far more often on the
// 5090 (test/tw_warhammer_shaders part 25). mods::shader gives a hash one runtime replacement, but the luma statistics have
// two codes (ours and the fix), so both come through get_replacement_pipeline (LumaStatsPipeline) as add-on-owned shaders
// while on_replace (LumaStatsCode not empty) says a row is on. The hash's own `.code` is cleared in BuildRuntimeData, so
// mods::shader queues no replacement for it: when LumaStatsPipeline has no shader, nothing is bound and the game's bytes run.
namespace tw::modded_auto_exposure {

namespace internal {
struct LumaLastSum {
  std::shared_mutex mutex;
  ID3D11Device* device = nullptr;  // its buffer's (compared only)
  Microsoft::WRL::ComPtr<ID3D11Buffer> sum;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> game_view;  // the game's t1 while ours is bound (BindLastSum)
  bool logged = false;
};
static LumaLastSum luma_last_sum;
struct LumaStatsShader {
  ID3D11Device* device = nullptr;  // compared only
  const uint8_t* code = nullptr;
  // Null after a failed create (logged once): LumaStatsPipeline returns no shader, so the game's bytes run.
  Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader;
};
struct LumaStatsShaders {
  std::shared_mutex mutex;
  std::vector<LumaStatsShader> shaders;
};
static LumaStatsShaders luma_stats_shaders;
}  // namespace internal

// The luma statistics' code for the rows (R-642): the Exposure Meter Fix's while it is on, ours (Modded Auto Exposure) while
// that is, else none: the game's own bytes.
inline std::span<const uint8_t> LumaStatsCode(bool highlight_protection, bool meter_fix, std::span<const uint8_t> ours,
                                              std::span<const uint8_t> meter_fix_code) {
  if (meter_fix) return meter_fix_code;
  if (highlight_protection) return ours;
  return {};
}

// get_replacement_pipeline: `code` (LumaStatsCode's; `meter_fix_code` names it in the log) made on the command list's
// device once, bound by mods::shader in the game's place for the dispatch. No code (a row turned off since on_replace) or
// a failed create: no shader, the game's bytes run.
inline reshade::api::pipeline LumaStatsPipeline(reshade::api::command_list* cmd_list, std::span<const uint8_t> code,
                                                std::span<const uint8_t> meter_fix_code) {
  if (code.empty() || cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {0u};
  auto* device = reinterpret_cast<ID3D11Device*>(cmd_list->get_device()->get_native());
  auto& state = internal::luma_stats_shaders;
  const auto is_code_on_device = [&](const internal::LumaStatsShader& entry) {
    return entry.device == device && entry.code == code.data();
  };
  {
    const std::shared_lock lock(state.mutex);
    if (auto found = std::ranges::find_if(state.shaders, is_code_on_device); found != state.shaders.end()) {
      return {reinterpret_cast<uintptr_t>(found->shader.Get())};
    }
  }
  const std::unique_lock lock(state.mutex);
  auto found = std::ranges::find_if(state.shaders, is_code_on_device);
  if (found == state.shaders.end()) {
    const char* name = (code.data() == meter_fix_code.data() ? "Exposure Meter Fix" : "Modded Auto Exposure");
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader;
    if (SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) {
      renodx::utils::log::i(std::format("[Total War] First run: the luma statistics' {} ({} bytes).", name, code.size()));
    } else {
      renodx::utils::log::e(std::format("[Total War] Luma statistics: CreateComputeShader failed for the {}; the game's light meter stays.", name));
    }
    found = state.shaders.insert(state.shaders.end(), internal::LumaStatsShader{.device = device, .code = code.data(), .shader = std::move(shader)});
  }
  return {reinterpret_cast<uintptr_t>(found->shader.Get())};
}

// At the game's clear (row on): last frame's sum (bytes 8 - 11 of the statistics at u0) copied out.
inline void OnClear(reshade::api::command_list* cmd_list) {
  auto* native = twattila::rt_scene::internal::NativeContext(cmd_list);
  if (native == nullptr) return;
  Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> stats_view;
  native->CSGetUnorderedAccessViews(0, 1, stats_view.GetAddressOf());
  if (!stats_view) return;
  Microsoft::WRL::ComPtr<ID3D11Resource> resource;
  stats_view->GetResource(resource.GetAddressOf());
  Microsoft::WRL::ComPtr<ID3D11Buffer> stats;
  if (FAILED(resource.As(&stats))) return;
  D3D11_BUFFER_DESC stats_desc = {};
  stats->GetDesc(&stats_desc);
  if (stats_desc.ByteWidth < 12) return;
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  auto& state = internal::luma_last_sum;
  const std::unique_lock lock(state.mutex);
  if (state.device != device.Get()) {
    state.view.Reset();
    state.sum.Reset();
    state.device = nullptr;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                    .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX,
                                                       .BufferEx = {.FirstElement = 0, .NumElements = 4, .Flags = D3D11_BUFFEREX_SRV_FLAG_RAW}};
    if (FAILED(device->CreateBuffer(&desc, nullptr, state.sum.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(state.sum.Get(), &view_desc, state.view.GetAddressOf()))) {
      state.view.Reset();
      state.sum.Reset();
      return;
    }
    state.device = device.Get();
  }
  const D3D11_BOX sum_bytes = {.left = 8, .top = 0, .front = 0, .right = 12, .bottom = 1, .back = 1};
  native->CopySubresourceRegion(state.sum.Get(), 0, 0, 0, 0, stats.Get(), 0, &sum_bytes);
  if (!std::exchange(state.logged, true)) {
    renodx::utils::log::i("[Total War] First run: Modded Auto Exposure: last frame's luma sum kept for the metered maximum.");
  }
}

// Around our compute_luma_stats (row on): last frame's sum bound at its t1 (nothing there in ATN's traces), the game's own
// put back after.
inline void BindLastSum(reshade::api::command_list* cmd_list, bool bind) {
  auto* native = twattila::rt_scene::internal::NativeContext(cmd_list);
  if (native == nullptr) return;
  auto& state = internal::luma_last_sum;
  const std::unique_lock lock(state.mutex);
  if (bind) {
    native->CSGetShaderResources(1, 1, state.game_view.ReleaseAndGetAddressOf());
    native->CSSetShaderResources(1, 1, state.view.GetAddressOf());  // t1: t_luma_last_sum
  } else {
    native->CSSetShaderResources(1, 1, state.game_view.GetAddressOf());
    state.game_view.Reset();
  }
}

// Their buffer's and shaders' device (nullptr: the addon's end, DetachAddon).
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device != nullptr && device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native_device = (device != nullptr) ? reinterpret_cast<ID3D11Device*>(device->get_native()) : nullptr;
  {
    auto& state = internal::luma_last_sum;
    const std::unique_lock lock(state.mutex);
    if (device == nullptr || state.device == native_device) {
      state.view.Reset();
      state.game_view.Reset();
      state.sum.Reset();
      state.device = nullptr;
    }
  }
  auto& state = internal::luma_stats_shaders;
  const std::unique_lock lock(state.mutex);
  std::erase_if(state.shaders, [&](const internal::LumaStatsShader& entry) { return device == nullptr || entry.device == native_device; });
}

}  // namespace tw::modded_auto_exposure
