/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <string>

#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./frame_generation.hpp"
#include "./nvapi.hpp"

// NVIDIA Reflex for the game's own presents (frame generation off, or FSR's; DLSS's and XeSS's pace the game in the helper):
// NVAPI's low latency sleep mode on the game's D3D11 device, its Sleep right after each present (the next frame starts
// only as the GPU will need it) and the frame's latency markers around them. With Reflex Off the sleep mode is set off
// and Sleep and the markers still run (no pacing: src: Streamline ProgrammingGuideReflex.md:171, :177, :374, Sleep and
// the markers "must always be called even when Reflex Low Latency mode is Off", the HUD's App Called Sleep 1). NVIDIA
// GPUs only: elsewhere nothing runs.
// [OURS: no PC latency ping. It answers PC Latency Stats' window message from the game's own message pump
// (ProgrammingGuidePCL.md:17), which the addon does not run: the PC latency shown lacks the input's wait before the frame.]
namespace twattila::reflex {

namespace internal {

using Microsoft::WRL::ComPtr;

// nvapi.h's NV_SET_SLEEP_MODE_PARAMS_V1 and NV_LATENCY_MARKER_PARAMS_V1 (version: the size, 1 << 16).
struct SleepModeParams {
  uint32_t version = 0;
  uint8_t low_latency_mode = 0;
  uint8_t low_latency_boost = 0;
  uint32_t minimum_interval_us = 0;  // 0: no frame rate limit
  uint8_t use_markers_to_optimize = 0;
  uint8_t use_min_queue_time = 0;
  std::array<uint8_t, 30> reserved = {};
};
static_assert(sizeof(SleepModeParams) == 44);

struct LatencyMarkerParams {
  uint32_t version = 0;
  uint64_t frame_id = 0;
  uint32_t marker_type = 0;
  uint64_t reserved_value = 0;
  std::array<uint8_t, 56> reserved = {};
};
static_assert(sizeof(LatencyMarkerParams) == 88);

// NV_LATENCY_MARKER_TYPE.
constexpr uint32_t SIMULATION_START = 0, SIMULATION_END = 1, RENDERSUBMIT_START = 2, RENDERSUBMIT_END = 3,
                   PRESENT_START = 4, PRESENT_END = 5;

using SetSleepMode = int(__cdecl*)(IUnknown* device, SleepModeParams* params);
using Sleep = int(__cdecl*)(IUnknown* device);
using SetLatencyMarker = int(__cdecl*)(IUnknown* device, LatencyMarkerParams* params);

struct State {
  std::shared_mutex mutex;
  bool loaded = false;  // NVAPI looked for (the functions null: none)
  SetSleepMode set_sleep_mode = nullptr;
  Sleep sleep = nullptr;
  SetLatencyMarker set_latency_marker = nullptr;
  ComPtr<ID3D11Device> device;  // the game's, with the sleep mode below asked of it
  uint32_t mode = 0;            // asked: 0 off, 1 on, 2 on + boost
  uint32_t frame_limit = 0;     // asked: rendered frames per second (0: none)
  bool paced = false;           // asked: frame generation paces the game (nothing of this runs)
  bool running = false;         // Sleep and the markers run: NVAPI took the sleep mode (on or off), not paced
  uint64_t frame = 0;           // the markers' frame id (strictly increasing)
};

static State state;
// The frame waits for its first commands (StartSubmission): tested at every call below, without the lock.
static std::atomic_bool submission_waits = false;

// This frame's latency marker `type` (the lock held).
inline void Mark(uint32_t type) {
  if (!state.running || state.set_latency_marker == nullptr) return;
  LatencyMarkerParams params = {.version = sizeof(LatencyMarkerParams) | (1u << 16), .frame_id = state.frame, .marker_type = type};
  state.set_latency_marker(state.device.Get(), &params);
}

// The game's simulation ends where its frame's commands start (the lock held): once a frame, at the first Direct3D call the
// add-on sees after the present: a buffer's or texture's map or update, a copy, viewports or render targets bound (the
// callbacks of anti_aliasing.hpp, object_motion.hpp and rt_core.hpp, and the one below). [NV: RENDERSUBMIT_START "should
// come before any Direct3D calls are made for the given frame", nvapi.h NvAPI_D3D_SetLatencyMarker.] [OURS: the engine's
// own end of its simulation is not visible to an add-on, so the calls before that first one (shaders, views and states
// bound) count as simulation.]
inline void StartSubmission() {
  if (!submission_waits.exchange(false, std::memory_order_relaxed)) return;
  Mark(SIMULATION_END);
  Mark(RENDERSUBMIT_START);
}

// A Direct3D call on `device`, or on its context `cmd_list` (a deferred one's calls are not the frame's yet; a map or an
// update names the device alone, so a deferred context's counts).
inline void OnFrameCall(reshade::api::device* device) {
  if (!submission_waits.load(std::memory_order_relaxed)) return;
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(state.mutex);
  if (native == state.device.Get()) StartSubmission();
}

inline void OnFrameCall(reshade::api::command_list* cmd_list) {
  if (!submission_waits.load(std::memory_order_relaxed)) return;
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  if (reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native())->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  OnFrameCall(cmd_list->get_device());
}

inline void OnBindRenderTargets(reshade::api::command_list* cmd_list, uint32_t, const reshade::api::resource_view*,
                                reshade::api::resource_view) {
  OnFrameCall(cmd_list);
}

// Before the game's present: its frame submitted, the present starting. D3D11 swap chains only: a D3D9 game presenting
// through RenoDX's DX11 proxy (R.U.S.E.) has two presents a frame, and the proxy's is the device Reflex runs on.
inline void OnPresent(reshade::api::command_queue*, reshade::api::swapchain* swapchain, const reshade::api::rect*,
                      const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  if (swapchain->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  const std::unique_lock lock(state.mutex);
  // A frame without such a call (nothing drawn): its markers stay whole and in order.
  StartSubmission();
  Mark(RENDERSUBMIT_END);
  Mark(PRESENT_START);
}

// After it: the next frame waits in Reflex's sleep until the GPU will need it, then starts.
inline void OnFinishPresent(reshade::api::command_queue*, reshade::api::swapchain* swapchain) {
  if (swapchain->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  std::unique_lock lock(state.mutex);
  if (!state.running || state.sleep == nullptr) return;
  Mark(PRESENT_END);
  ++state.frame;
  const ComPtr<ID3D11Device> device = state.device;
  const Sleep sleep = state.sleep;
  lock.unlock();
  sleep(device.Get());
  lock.lock();
  Mark(SIMULATION_START);
  submission_waits.store(state.running, std::memory_order_relaxed);
}

}  // namespace internal

// Every present (anti_aliasing.hpp): Reflex `mode` (0 off, 1 on, 2 on + boost) and its `frame_limit` (rendered frames
// per second, 0 none) on the game's device, while no frame generation paces the game itself (DLSS's Reflex, XeSS's Xe Low
// Latency, which takes no other). The GPU's vendor read from that device first (once: every add-on with Reflex, its
// NVIDIA-only rows by it).
inline void Update(reshade::api::swapchain* swapchain, uint32_t mode, uint32_t frame_limit) {
  // As the present callbacks: Sleep and the markers never run for another (Warhammer I / II in DX12).
  if (swapchain->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  auto& state = internal::state;
  const bool paced = frame_generation::Presenting() && dlaa_bridge::FrameGenerationBackend() != dlaa_bridge::FG_BACKEND_FSR;
  auto* device = reinterpret_cast<ID3D11Device*>(swapchain->get_device()->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&device);
  dlaa_bridge::ReadGpuVendor(device);
  // On by default (the rows' NVIDIA QA default): another vendor's GPU stays off, its row hidden.
  const uint32_t wanted = ((paced || !dlaa_bridge::OnNvidia()) ? 0u : mode);
  const uint32_t wanted_limit = (wanted != 0 ? frame_limit : 0u);
  const std::unique_lock lock(state.mutex);
  if (state.loaded && wanted == state.mode && wanted_limit == state.frame_limit && paced == state.paced
      && device == state.device.Get()) {
    return;
  }
  if (!state.loaded) {
    state.loaded = true;
    // Another vendor's GPU: NVAPI not even looked for.
    if (dlaa_bridge::OnNvidia()) {
      state.set_sleep_mode = reinterpret_cast<internal::SetSleepMode>(nvapi::Function(0xAC1CA9E0));
      state.sleep = reinterpret_cast<internal::Sleep>(nvapi::Function(0x852CD1D2));
      state.set_latency_marker = reinterpret_cast<internal::SetLatencyMarker>(nvapi::Function(0xD9984C05));
    }
  }
  state.mode = wanted;
  state.frame_limit = wanted_limit;
  state.paced = paced;
  state.device = device;
  if (state.set_sleep_mode == nullptr || state.sleep == nullptr || device == nullptr) {
    state.running = false;
    if (wanted != 0) renodx::utils::log::w("[Total War] Reflex: NVIDIA's NVAPI is not available (not an NVIDIA GPU?).");
    return;
  }
  internal::SleepModeParams params = {
      .version = sizeof(internal::SleepModeParams) | (1u << 16),
      .low_latency_mode = static_cast<uint8_t>(wanted != 0 ? 1 : 0),
      .low_latency_boost = static_cast<uint8_t>(wanted == 2 ? 1 : 0),
      .minimum_interval_us = (wanted_limit != 0 ? 1000000u / wanted_limit : 0u),
  };
  const int result = state.set_sleep_mode(device, &params);
  state.running = (result == 0 && !paced);
  const char* mode_name = (paced ? "frame generation paces the game" : (wanted == 0 ? "off" : (wanted == 2 ? "on + boost" : "on")));
  const std::string limit_text = (wanted_limit != 0 ? ", frame rate limit " + std::to_string(wanted_limit) : std::string());
  const std::string result_text = (result == 0 ? std::string(".") : " refused by NVAPI (" + std::to_string(result) + ").");
  renodx::utils::log::i("[Total War] Reflex: ", mode_name, limit_text, result_text);
}

inline void Install() {
  reshade::register_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::register_event<reshade::addon_event::finish_present>(internal::OnFinishPresent);
  reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindRenderTargets);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::unregister_event<reshade::addon_event::finish_present>(internal::OnFinishPresent);
  reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindRenderTargets);
}

// The game's device is going away: Reflex with it.
inline void OnDestroyDevice(ID3D11Device* device) {
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.device.Get() != device) return;
  internal::state.device.Reset();
  internal::state.mode = 0;
  internal::state.frame_limit = 0;
  internal::state.running = false;
}

}  // namespace twattila::reflex
