/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11.h>

#include <atomic>
#include <cstdint>
#include <format>
#include <mutex>
#include <shared_mutex>

#include "../../utils/log.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_generation.hpp"

#if defined(TWATTILA_ANTI_LAG)
#include "./ffx_antilag2/ffx_antilag2_dx11.h"
#endif

// AMD Anti-Lag 2 for the game's own presents, Reflex's counterpart on a Radeon (RX 5000 and newer, driver 24.6.1 and newer), by AMD's own
// Direct3D 11 header (ffx_antilag2, unchanged), which is for 64-bit alone. [AMD: ffx_antilag2_dx11.h, "call this just before the input
// to the game is polled"; so do AMD's samples: AntiLag2-SDK sample_dx11 Sample.cpp PreMessagePump, FidelityFX SDK 2.4.0 Cauldron2
// framework_win.cpp:381-384.] Here right after the present (reflex.hpp OnFinishPresent): the game polls its input as soon as it returns.
// It rests while frame generation presents: Xe Low Latency takes no other beside it, and with FSR's AMD's marks for generated frames
// exist in Direct3D 12 alone, in another process here.
namespace twattila::anti_lag {

// The row "AMD Anti-Lag 2" (0 off, 1 on) is bound to this; below 0: a game without the row, AMD's driver is never asked there.
inline float row = -1.f;
// Frame Rate Limit's (rendered frames per second, 0 none), as far as Anti-Lag 2 is on [AMD: Update's maxFPS].
inline std::atomic<uint32_t> frame_limit = 0;

namespace internal {

inline std::atomic_bool available = false;

}  // namespace internal

// AMD's driver took it on this device: the row shows.
inline bool Available() { return internal::available.load(std::memory_order_relaxed); }

// It delays the game's frames, and holds Frame Rate Limit with them.
inline bool Paces() { return Available() && row > 0.f && !frame_generation::Presenting(); }

#if defined(TWATTILA_ANTI_LAG)

namespace internal {

struct State {
  std::shared_mutex mutex;
  AMD::AntiLag2DX11::Context context;  // the same one in every call [AMD: "use the *same* context object everywhere"]
  bool asked = false;                  // Initialize was called for this device
  bool enabled = false;                // as last told to the driver
};
static State state;

}  // namespace internal

// Once a frame, right after the game's present: AMD's delay. Off, the driver hears it once and then nothing [AMD: "if the state has
// not been set to 'enabled' this call will have no effect"].
inline void Wait() {
  if (row < 0.f || dlaa_bridge::gpu_vendor.load(std::memory_order_relaxed) != 0x1002) return;
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  if (!state.asked) {
    state.asked = true;
    const HRESULT result = AMD::AntiLag2DX11::Initialize(&state.context);
    internal::available = (result == S_OK);
    renodx::utils::log::i("[Total War] AMD Anti-Lag 2: ", (result == S_OK ? "available." : std::format("not available (0x{:08X}).", static_cast<uint32_t>(result))));
  }
  if (!Available()) return;
  const bool on = Paces();
  if (!on && !state.enabled) return;
  if (on != state.enabled) {
    renodx::utils::log::i("[Total War] AMD Anti-Lag 2: ", (on ? "on." : "off."));
  }
  state.enabled = on;
  if (const HRESULT result = AMD::AntiLag2DX11::Update(&state.context, on, (on ? frame_limit.load(std::memory_order_relaxed) : 0u)); result != S_OK) {
    renodx::utils::log::w("[Total War] AMD Anti-Lag 2 stopped: ", std::format("0x{:08X}.", static_cast<uint32_t>(result)));
    internal::available = false;
    state.enabled = false;
    AMD::AntiLag2DX11::DeInitialize(&state.context);
  }
}

// The game's device is going away, and AMD's driver with it, or the add-on is.
inline void Stop() {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  AMD::AntiLag2DX11::DeInitialize(&state.context);
  internal::available = false;
  state.asked = false;
  state.enabled = false;
}

#else

inline void Wait() {}
inline void Stop() {}

#endif

}  // namespace twattila::anti_lag
