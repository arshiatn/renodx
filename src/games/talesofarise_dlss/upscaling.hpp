/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>

#include <cstdint>
#include <mutex>

#include "../twattila/dlaa_bridge.hpp"

// The helper's bridge (twattila/dlaa_bridge.hpp: renodx-tw-dlaa64.exe next to the add-on, one a process) as the Unreal
// add-ons use it (Expeditions: Rome's and Tales of Arise's dlss_graphics.hpp): the upscaler at the temporal pass (DLSS,
// Ray Reconstruction, FSR or XeSS in place of the game's TAA), frame generation and the ray tracing (their
// ray_tracing.hpp). Every Prepare asks the same (PrepareBridge): another set would make all of its textures again. The
// bridge is the swap chain's size, the output's.
namespace talesofarise::upscaling {

// What the bridge serves, set each present: the ray tracing (installed), its guides (reflections, paths, Ray
// Reconstruction) and reflections, the upscaler (0 none, else dlaa_bridge::UPSCALER_* + 1), Ray Reconstruction (0 off,
// else its NGX preset + 1) and its Reflection Distance Hint (anti_aliasing::Settings), frame generation (its frames'
// format: frame_generation::Format, unknown while off; its backend) and the size.
struct BridgeUse {
  bool ray_tracing = false;
  bool guides = false;
  bool reflections = false;
  uint32_t upscaler = 0;
  uint32_t ray_reconstruction = 0;
  bool reflection_distance_hint = false;
  bool glow_guide = false;  // dlaa_bridge PrepareOptions::glow_guide, with Ray Reconstruction (Divinity 1)
  DXGI_FORMAT frame_format = DXGI_FORMAT_UNKNOWN;
  uint32_t frame_backend = twattila::dlaa_bridge::FG_BACKEND_DLSS;
  UINT width = 0;
  UINT height = 0;
};

namespace internal {
static std::mutex mutex;
static BridgeUse use;

// Whether `use` asks for Ray Reconstruction (DLSS's, its row on).
inline bool AsksRayReconstruction(const BridgeUse& use) {
  return use.upscaler == twattila::dlaa_bridge::UPSCALER_DLSS + 1 && use.ray_reconstruction != 0;
}
}  // namespace internal

// Each present. A use without Ray Reconstruction takes the bridge's flag down here: Off (the game's anti-aliasing)
// reaches no evaluation to do it, and these add-ons keep the set there (no dlaa_bridge Release), so its readers
// (GT-VBGI, the rays' resolve) would keep it until a restart.
inline void SetUse(const BridgeUse& use) {
  if (!internal::AsksRayReconstruction(use)) {
    twattila::dlaa_bridge::DropReconstruction();
  }
  const std::unique_lock lock(internal::mutex);
  internal::use = use;
}

inline BridgeUse Use() {
  const std::unique_lock lock(internal::mutex);
  return internal::use;
}

// Whether the G-buffer guides are written this frame (Expeditions' sun draw; Tales' first lighting draw for the helper's
// rays, its input preparation for Ray Reconstruction): reflections, paths (not Tales' yet), Ray Reconstruction.
inline bool Guides() {
  const BridgeUse use = Use();
  return use.guides || internal::AsksRayReconstruction(use);
}

// The bridge for what it serves; false: not available (no helper next to the add-on: nothing started, no wait; no size yet).
inline bool PrepareBridge(ID3D11Device* device) {
  const BridgeUse use = Use();
  if (use.width == 0 || use.height == 0 || !twattila::dlaa_bridge::HelperInstalled()) return false;
  return twattila::dlaa_bridge::Prepare(device, use.width, use.height, Guides(), use.ray_tracing, use.frame_format, use.reflections,
                                        (use.upscaler != 0) ? use.upscaler - 1 : twattila::dlaa_bridge::UPSCALER_DLSS, use.frame_backend,
                                        0u, use.ray_reconstruction != 0 && use.reflection_distance_hint,
                                        {.glow_guide = use.glow_guide && use.ray_reconstruction != 0});
}

}  // namespace talesofarise::upscaling
