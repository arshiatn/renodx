/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <TraceLoggingProvider.h>
#include <d3d11.h>
#include <evntrace.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <random>
#include <shared_mutex>
#include <string>
#include <utility>

#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./anti_lag.hpp"
#include "./frame_generation.hpp"
#include "./nvapi.hpp"

// NVIDIA Reflex for the game's own presents (frame generation off, or FSR's; DLSS's and XeSS's pace the game in the helper):
// NVAPI's low latency sleep mode on the game's D3D11 device, its Sleep right after each present = the frame's start [NV: RTX
// Remix rtx_reflex.h:103-104] (it starts only as the GPU will need it) and the frame's latency markers around them. With
// Reflex Off the sleep mode is set off and Sleep and the markers still run (no pacing: src: Streamline
// ProgrammingGuideReflex.md:171, :177, :374, Sleep and the markers "must always be called even when Reflex Low Latency mode
// is Off", the HUD's App Called Sleep 1). NVIDIA GPUs only.
// On every GPU NVIDIA's PC Latency Stats, for FrameView and the NVIDIA overlay [NV: ProgrammingGuidePCL.md:115-116, "supported
// on all GPU hardwares, vendors, and driver versions"; ProgrammingGuideReflex.md:251]: the markers as its trace events, and
// its ping, a window message whose wait in the game's message queue stands for an input's (PC_LATENCY_PING below). Beside
// FSR's and XeSS's Frame Generation too ("the application should always make the same slPCLSetMarker calls"); with DLSS's,
// Streamline in the helper sends them.
// On AMD's GPUs, in a game with the row, AMD Anti-Lag 2 waits in Sleep's place (anti_lag.hpp).
// Reflex Sync (nvapi.h NvAPI_D3D_SetReflexSync) is not sent: only Streamline's frame generation fills it (sl.chi generic.cpp:1377-1405),
// and NVIDIA has no text for a program without it.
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
                   PRESENT_START = 4, PRESENT_END = 5, TRIGGER_FLASH = 7, PC_LATENCY_PING = 8;

using SetSleepMode = int(__cdecl*)(IUnknown* device, SleepModeParams* params);
using Sleep = int(__cdecl*)(IUnknown* device);
using SetLatencyMarker = int(__cdecl*)(IUnknown* device, LatencyMarkerParams* params);
using GetDriverAndBranchVersion = int(__cdecl*)(uint32_t* version, char* branch);

struct State {
  std::shared_mutex mutex;
  bool loaded = false;  // NVAPI looked for (the functions null: none)
  SetSleepMode set_sleep_mode = nullptr;
  Sleep sleep = nullptr;
  SetLatencyMarker set_latency_marker = nullptr;
  bool driver_flash = false;    // the driver draws Reflex's flash indicator itself, by the player's setting
  ComPtr<ID3D11Device> device;  // the game's, with the sleep mode below asked of it
  uint32_t mode = 0;            // asked: 0 off, 1 on, 2 on + boost
  uint32_t frame_limit = 0;     // asked: rendered frames per second (0: none)
  bool paced = false;           // asked: frame generation paces the game (no Sleep, no driver's markers)
  bool marking = false;         // the markers run as trace events: the device known, not DLSS's frame generation
  bool running = false;         // Sleep and the driver's markers run too: NVAPI took the sleep mode (on or off)
  uint64_t frame = 0;           // the markers' frame id (strictly increasing)
  bool in_present = false;      // from OnPresent to its OnFinishPresent
};

static State state;
// The frame waits for its first commands (StartSubmission): tested at every call below, without the lock.
static std::atomic_bool submission_waits = false;

// PC Latency Stats [NV: ProgrammingGuidePCL.md :13-20; what Streamline's sl.pcl does inside the game with frame generation
// off, so without Streamline it is done here: its provider, event names and fields are the tools' interface]. While a tool
// listens and the game's window is in front, every 100-300 ms: a PCLStatsInput event, and the message posted to that
// window. The window's procedure notes it and passes it on. The marker's frame is the one that picks the message up: read on
// the presenting thread before the frame's first commands, the frame that has started (StartSubmission); read later, or on
// another thread, the next one (OnFinishPresent).
TRACELOGGING_DEFINE_PROVIDER(pcl_provider, "PCLStatsTraceLoggingProvider",
                             (0x0d216f06, 0x82a6, 0x4d49, 0xbc, 0x4f, 0x8f, 0x38, 0xae, 0x56, 0xef, 0xab));

struct Pinger {
  std::atomic_bool wanted = false;        // a tool listens (OnProviderControl)
  std::atomic_bool active = false;        // State::marking
  std::atomic_bool pinged = false;        // the message left the game's queue on another thread than the presenting one
  std::atomic_bool pinged_here = false;   // it left the queue on the presenting thread
  std::atomic<DWORD> present_thread = 0;  // the thread of the last present
  std::atomic_bool clicked = false;       // the left mouse button went down since the last submission start
  std::atomic<HWND> window = nullptr;     // the game's, WindowProcedure in it
  UINT message = 0;
  PTP_TIMER timer = nullptr;
  std::atomic_bool stopping = false;
  std::minstd_rand random;
};
static Pinger pinger;
// The window's own procedure, kept with it (WindowProcedure passes every message on to it).
constexpr const wchar_t* PROCEDURE_PROPERTY = L"RenoDX_TW_PCL_PROCEDURE";
constexpr const wchar_t* STAYS_PROPERTY = L"RenoDX_TW_PCL_STAYS";  // ReleaseWindow left it below another

inline void WINAPI OnProviderControl(const GUID*, ULONG control, UCHAR, ULONGLONG, ULONGLONG, EVENT_FILTER_DESCRIPTOR*, void*) {
  if (control == EVENT_CONTROL_CODE_CAPTURE_STATE) {
    TraceLoggingWrite(pcl_provider, "PCLStatsFlags", TraceLoggingUInt32(0u, "Flags"));
  } else {
    pinger.wanted = control == EVENT_CONTROL_CODE_ENABLE_PROVIDER;
  }
}

inline LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM w, LPARAM l) {
  const auto next = reinterpret_cast<WNDPROC>(GetPropW(window, PROCEDURE_PROPERTY));
  if (message == pinger.message) {
    if (GetCurrentThreadId() == pinger.present_thread) {
      pinger.pinged_here = true;
    } else {
      pinger.pinged = true;
    }
  }
  if (pinger.active && (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK)) {
    pinger.clicked = true;
  }
  if (message == WM_NCDESTROY) {
    HWND gone = window;
    pinger.window.compare_exchange_strong(gone, nullptr);
    RemovePropW(window, PROCEDURE_PROPERTY);
    RemovePropW(window, STAYS_PROPERTY);
  }
  return (IsWindowUnicode(window) != FALSE) ? CallWindowProcW(next, window, message, w, l) : CallWindowProcA(next, window, message, w, l);
}

inline void ArmPing() {
  const ULARGE_INTEGER due = {.QuadPart = 0ull - std::uniform_int_distribution<uint64_t>(100, 300)(pinger.random) * 10000ull};  // from now, 100 ns
  FILETIME due_time = {.dwLowDateTime = due.LowPart, .dwHighDateTime = due.HighPart};
  SetThreadpoolTimer(pinger.timer, &due_time, 0, 0);
}

inline void CALLBACK OnPingTimer(PTP_CALLBACK_INSTANCE, void*, PTP_TIMER) {
  if (const HWND window = pinger.window; pinger.wanted && pinger.active && window != nullptr && GetForegroundWindow() == window) {
    TraceLoggingWrite(pcl_provider, "PCLStatsInput", TraceLoggingUInt32(pinger.message, "MsgId"));
    PostMessageW(window, pinger.message, 0, 0);
  }
  if (!pinger.stopping) ArmPing();
}

// WindowProcedure out of the window again; where another procedure was put above it since, it stays there and passes on.
// Either way the module stays loaded from here on: a message can still be inside WindowProcedure (a game that lets its
// device go in WM_CLOSE unloads the add-ons in there), and it returns into this code.
inline void ReleaseWindow() {
  const HWND window = pinger.window.exchange(nullptr);
  if (window == nullptr) return;
#if !defined(CONTROL_REFLEX_UNPINNED)  // tw_reflex_ping P6
  HMODULE pinned = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&WindowProcedure), &pinned);
#endif
  const bool unicode = IsWindowUnicode(window) != FALSE;
  if (reinterpret_cast<WNDPROC>(unicode ? GetWindowLongPtrW(window, GWLP_WNDPROC) : GetWindowLongPtrA(window, GWLP_WNDPROC)) == &WindowProcedure) {
    const auto own = reinterpret_cast<LONG_PTR>(GetPropW(window, PROCEDURE_PROPERTY));
    unicode ? SetWindowLongPtrW(window, GWLP_WNDPROC, own) : SetWindowLongPtrA(window, GWLP_WNDPROC, own);
    // The property stays: that message reads it.
    return;
  }
  SetPropW(window, STAYS_PROPERTY, window);
}

// The window the game presents to (the lock held): its messages pass WindowProcedure, its pings start.
inline void FollowWindow(HWND window) {
  if (window == pinger.window || window == nullptr) return;
  ReleaseWindow();
  if (pinger.message == 0) pinger.message = RegisterWindowMessageW(L"PC_Latency_Stats_Ping");
  const bool unicode = IsWindowUnicode(window) != FALSE;
  const LONG_PTR own = unicode ? GetWindowLongPtrW(window, GWLP_WNDPROC) : GetWindowLongPtrA(window, GWLP_WNDPROC);
  if (pinger.message == 0 || own == 0) return;
  if (GetPropW(window, STAYS_PROPERTY) == nullptr) {
    if (SetPropW(window, PROCEDURE_PROPERTY, reinterpret_cast<HANDLE>(own)) == FALSE) return;
    unicode ? SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&WindowProcedure))
            : SetWindowLongPtrA(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&WindowProcedure));
  }
  pinger.window = window;
  if (pinger.timer == nullptr) {
    pinger.random.seed(GetTickCount());
    pinger.timer = CreateThreadpoolTimer(&OnPingTimer, nullptr, nullptr);
    if (pinger.timer != nullptr) ArmPing();
  }
}

inline void StopPings() {
  if (pinger.timer != nullptr) {
    // Twice: a callback already running can arm it once more behind the first.
    pinger.stopping = true;
    for (int pass = 0; pass < 2; ++pass) {
      SetThreadpoolTimer(pinger.timer, nullptr, 0, 0);
      WaitForThreadpoolTimerCallbacks(pinger.timer, TRUE);
    }
    CloseThreadpoolTimer(pinger.timer);
    pinger.timer = nullptr;
    pinger.stopping = false;
  }
  ReleaseWindow();
}

// This frame's latency marker `type` (the lock held): the trace event on every GPU, the driver's own where Reflex runs, its
// flash only where it draws the indicator [NV: Streamline 2.14.16 sl.reflex reflexEntry.cpp:380-386], the ping too [NV: RTX
// Remix rtx_reflex.cpp:244, :576-595; Streamline keeps that one from the driver, reflexEntry.cpp:382].
inline void Mark(uint32_t type) {
  if (!state.marking) return;
  TraceLoggingWrite(pcl_provider, "PCLStatsEvent", TraceLoggingUInt32(type, "Marker"), TraceLoggingUInt64(state.frame, "FrameID"));
  if (!state.running || state.set_latency_marker == nullptr || (type == TRIGGER_FLASH && !state.driver_flash)) return;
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
  // The game read its messages after this frame's simulation start: this frame's number [NV: ProgrammingGuidePCL.md :17-20,
  // :163-167; RTX Remix rtx_reflex.cpp:205-242].
  if (pinger.pinged_here.exchange(false)) {
    Mark(PC_LATENCY_PING);
  }
  Mark(SIMULATION_END);
  // [NV: ProgrammingGuideReflex.md:142-147, the application "should always check for left mouse button clicks and send the
  // trigger flash markers"; its place as the helper's with frame generation (fg_d3d12.hpp).]
  if (pinger.clicked.exchange(false)) {
    Mark(TRIGGER_FLASH);
  }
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
  state.in_present = true;
  // A frame without such a call (nothing drawn): its markers stay whole and in order.
  StartSubmission();
  Mark(RENDERSUBMIT_END);
  Mark(PRESENT_START);
}

// After it: the next frame waits in Reflex's sleep (where it runs) until the GPU will need it, then starts. Not after a test
// present (DXGI_PRESENT_TEST, a covered window's poll): no frame, and ReShade raises no present event for it.
inline void OnFinishPresent(reshade::api::command_queue*, reshade::api::swapchain* swapchain) {
  if (swapchain->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  std::unique_lock lock(state.mutex);
  if (!std::exchange(state.in_present, false) || !state.marking) return;
  Mark(PRESENT_END);
  ++state.frame;
  pinger.present_thread = GetCurrentThreadId();
  FollowWindow(static_cast<HWND>(swapchain->get_hwnd()));
  if (state.running && state.sleep != nullptr) {
    const ComPtr<ID3D11Device> device = state.device;
    const Sleep sleep = state.sleep;
    lock.unlock();
    sleep(device.Get());
    lock.lock();
  } else {
    // Never beside Reflex's sleep. Its own lock is held meanwhile, not this one, which the game's calls take.
    lock.unlock();
    anti_lag::Wait();
    lock.lock();
  }
  // Both taken before the simulation starts: a message read on another thread, and one read here after the last frame's
  // first commands, belong to the frame that starts now.
  const bool pinged_elsewhere = pinger.pinged.exchange(false);
  const bool pinged_late = pinger.pinged_here.exchange(false);
  Mark(SIMULATION_START);
  if (pinged_elsewhere || pinged_late) {
    Mark(PC_LATENCY_PING);
  }
  submission_waits.store(state.marking, std::memory_order_relaxed);
}

}  // namespace internal

// Frame Rate Limit's row as the frames are paced (0: none). At least 20: the slider acts while it is pulled, and 1 or 2 fps would hold the
// menu with the game.
inline uint32_t FrameLimit(float row) {
  return (row < 1.f ? 0u : static_cast<uint32_t>(std::clamp(row, 20.f, 240.f)));
}

// Every present (anti_aliasing.hpp): Reflex `mode` (0 off, 1 on, 2 on + boost) and its `frame_limit` (rendered frames
// per second, 0 none; without Reflex too [NV: nvapi.h NvAPI_D3D_SetSleepMode "The settings are not dependent to each
// other"]) on the game's device, while no frame generation paces the game itself (DLSS's Reflex, XeSS's Xe Low
// Latency, which takes no other [Intel: XeLL developer guide 1.3 :135, "must disable other latency reduction solutions"]);
// the markers as trace events while Streamline does not send them (DLSS's). The GPU's vendor read from that device first
// (once: every add-on with Reflex, its NVIDIA-only rows by it).
inline void Update(reshade::api::swapchain* swapchain, uint32_t mode, uint32_t frame_limit) {
  // As the present callbacks: Sleep and the markers never run for another (Warhammer I / II in DX12).
  if (swapchain->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  auto& state = internal::state;
  const bool presenting = frame_generation::Presenting();
  const uint32_t backend = dlaa_bridge::FrameGenerationBackend();
  const bool paced = presenting && backend != dlaa_bridge::FG_BACKEND_FSR;
  auto* device = reinterpret_cast<ID3D11Device*>(swapchain->get_device()->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&device);
  dlaa_bridge::ReadGpuVendor(device);
  anti_lag::frame_limit.store(frame_limit, std::memory_order_relaxed);
  const bool marking = device != nullptr && !(presenting && backend == dlaa_bridge::FG_BACKEND_DLSS);
  // On by default (the rows' NVIDIA QA default): another vendor's GPU stays off, its row hidden.
  const uint32_t wanted = ((paced || !dlaa_bridge::OnNvidia()) ? 0u : mode);
  const uint32_t wanted_limit = ((paced || !dlaa_bridge::OnNvidia()) ? 0u : frame_limit);
  const std::unique_lock lock(state.mutex);
  if (state.loaded && wanted == state.mode && wanted_limit == state.frame_limit && paced == state.paced
      && marking == state.marking && device == state.device.Get()) {
    return;
  }
  if (!state.loaded) {
    state.loaded = true;
    // Another vendor's GPU: NVAPI not even looked for.
    if (dlaa_bridge::OnNvidia()) {
      state.set_sleep_mode = reinterpret_cast<internal::SetSleepMode>(nvapi::Function(0xAC1CA9E0));
      state.sleep = reinterpret_cast<internal::Sleep>(nvapi::Function(0x852CD1D2));
      state.set_latency_marker = reinterpret_cast<internal::SetLatencyMarker>(nvapi::Function(0xD9984C05));
      uint32_t driver = 0;
      std::array<char, 64> branch = {};
      const auto driver_version = reinterpret_cast<internal::GetDriverAndBranchVersion>(nvapi::Function(0x2926AAAD));
      // [NV: Streamline 2.14.16 sl.reflex reflexEntry.cpp:277-278, "since 511.23".]
      state.driver_flash = driver_version != nullptr && driver_version(&driver, branch.data()) == 0 && driver >= 51123;
    }
  }
  state.mode = wanted;
  state.frame_limit = wanted_limit;
  state.paced = paced;
  state.device = device;
  if (marking != state.marking) {
    state.marking = marking;
    internal::pinger.active = marking;
    // A click or a ping from before: with DLSS's frame generation the helper sends its own.
    internal::pinger.clicked = false;
    internal::pinger.pinged = false;
    internal::pinger.pinged_here = false;
    // The frame that stopped halfway keeps its number.
    ++state.frame;
    if (marking && !dlaa_bridge::OnNvidia()) {
      renodx::utils::log::i("[Total War] PC latency markers on (trace events alone: no Reflex on this GPU).");
    }
  }
  if (state.set_sleep_mode == nullptr || state.sleep == nullptr || device == nullptr) {
    state.running = false;
    if (wanted != 0 || wanted_limit != 0) {
      renodx::utils::log::w("[Total War] Reflex: NVIDIA's NVAPI is not available (not an NVIDIA GPU?).");
    }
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
  TraceLoggingRegisterEx(internal::pcl_provider, internal::OnProviderControl, nullptr);
  TraceLoggingWrite(internal::pcl_provider, "PCLStatsInit");
  reshade::register_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::register_event<reshade::addon_event::finish_present>(internal::OnFinishPresent);
  reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindRenderTargets);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::unregister_event<reshade::addon_event::finish_present>(internal::OnFinishPresent);
  reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindRenderTargets);
  internal::StopPings();
  anti_lag::Stop();
  TraceLoggingWrite(internal::pcl_provider, "PCLStatsShutdown");
  TraceLoggingUnregister(internal::pcl_provider);
}

// The game's device is going away: Reflex with it.
inline void OnDestroyDevice(ID3D11Device* device) {
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.device.Get() != device) return;
  internal::state.device.Reset();
  internal::state.mode = 0;
  internal::state.frame_limit = 0;
  internal::state.marking = false;
  internal::state.running = false;
  internal::pinger.active = false;
  internal::pinger.clicked = false;
  internal::pinger.pinged_here = false;
  anti_lag::Stop();
}

}  // namespace twattila::reflex
