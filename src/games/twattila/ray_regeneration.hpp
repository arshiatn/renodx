/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <utility>

#include "../../utils/log.hpp"
#include "../../utils/mutex.hpp"
#include "../../utils/settings.hpp"
#include "./dlaa_bridge.hpp"

// AMD FSR Ray Regeneration's half in the add-on (R-2413): the Ray Tracing Denoiser row of the cards that can run it
// (graphics_page.hpp), beside the row of every other card, and what the helper says about AMD's code (dlaa_bridge.h
// RT_DI_OK_RAY_REGENERATION, _INSIDE, _STOPPED; the helper's half: dlaa_helper/rrg_d3d12.hpp).
namespace twattila::ray_regeneration {

enum Denoiser : int { DENOISER_BUILT_IN, DENOISER_NRD, DENOISER_RAY_REGENERATION };

constexpr uint32_t AMD_VENDOR = 0x1002;
constexpr const char* KEY = "RayTracingDenoiserFsr";

// The page's row, null in a game without one: AMD's is never asked for there. It has no key until the card is known to be
// AMD's: a preset saves every row with a key, hidden ones too, and the other cards' ReShade.ini stay as they are.
static renodx::utils::settings::Setting* row = nullptr;

// The row in place of the other cards': the helper says that AMD's denoiser can run here.
inline bool Offered() {
  auto* const shared = dlaa_bridge::bridge.shared;
  return row != nullptr && shared != nullptr
         && (std::atomic_ref(shared->rt_di_ok).load(std::memory_order_relaxed) & dlaa_bridge::RT_DI_OK_RAY_REGENERATION) != 0u;
}

// The Denoiser of the row that is shown: `every_card`'s, or `amd`'s.
inline Denoiser Chosen(float every_card, float amd) { return static_cast<Denoiser>(static_cast<int>(Offered() ? amd : every_card)); }

// Every present, the vendor read before it (dlaa_bridge.hpp ReadGpuVendor).
inline void Update() {
  if (row == nullptr || dlaa_bridge::gpu_vendor.load(std::memory_order_relaxed) != AMD_VENDOR) return;
  if (row->key.empty()) {
    const std::unique_lock lock(renodx::utils::mutex::global_mutex);
    row->key = KEY;
    row->ReadFromConfig(renodx::utils::settings::GetCurrentPresetName())->Write();
  }
  // AMD's code stopped the helper or the graphics card: NRD, saved, or it would stop the next start too. Said once each time
  // the helper says so: the player may pick AMD's again.
  const auto& bridge = dlaa_bridge::bridge;
  const uint32_t answer = (bridge.shared != nullptr ? std::atomic_ref(bridge.shared->rt_di_ok).load(std::memory_order_relaxed) : 0u);
  // Not a helper that ended for a fresh one: that one reads the marker and answers _STOPPED itself.
  DWORD exit_code = STILL_ACTIVE;
  const bool ended_inside = (answer & dlaa_bridge::RT_DI_OK_RAY_REGENERATION_INSIDE) != 0u && bridge.watchdog.failed.load()
                            && !(GetExitCodeProcess(bridge.process, &exit_code) && exit_code == dlaa_bridge::HELPER_EXIT_RESTART);
  const bool stopped = ended_inside || (answer & dlaa_bridge::RT_DI_OK_RAY_REGENERATION_STOPPED) != 0u;
  static bool was_stopped = false;
  const bool said = std::exchange(was_stopped, stopped);
  if (!stopped || said || static_cast<int>(row->GetValue()) != DENOISER_RAY_REGENERATION) return;
  {
    const std::unique_lock lock(renodx::utils::mutex::global_mutex);
    row->Set(static_cast<float>(DENOISER_NRD))->Write();
  }
  // In every preset: one that never saved the row starts at its default, AMD's.
  for (const char* suffix : {"-preset1", "-preset2", "-preset3"}) {
    row->WriteToConfig(renodx::utils::settings::global_name + suffix);
  }
  renodx::utils::log::w("[Total War] AMD FSR Ray Regeneration stopped ", (ended_inside ? "the helper" : "an earlier helper or the graphics card"),
                        ": Ray Tracing Denoiser is set to NRD. Please send this log and renodx-tw-dlaa64.log.");
}

}  // namespace twattila::ray_regeneration
