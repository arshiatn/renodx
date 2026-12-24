/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
#include <utility>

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

// Whose render sizes `use` takes: Ray Reconstruction's own query's while it is asked for and not refused.
inline twattila::dlaa_bridge::RenderSizesFeature SizesFeature(const BridgeUse& use) {
  return (AsksRayReconstruction(use) && !twattila::dlaa_bridge::bridge.rr_refused) ? twattila::dlaa_bridge::RENDER_SIZES_RR
                                                                                  : twattila::dlaa_bridge::RENDER_SIZES_DLSS;
}
}  // namespace internal

// Each present. A use without Ray Reconstruction takes the bridge's flag down here: Off (the game's anti-aliasing)
// reaches no evaluation to do it, and the set can outlive it by some frames (the add-ons' Release waits for a warm-up's
// end), so its readers (GT-VBGI, the rays' resolve) would keep it.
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

// The bridge for what it serves; false: not available (no helper next to the add-on: nothing started, no wait; no size
// yet) or no upscaler (these games' rays need one too): the set given back then (the add-ons' present) isn't made again.
inline bool PrepareBridge(ID3D11Device* device) {
  const BridgeUse use = Use();
  if (use.upscaler == 0 || use.width == 0 || use.height == 0 || !twattila::dlaa_bridge::HelperInstalled()) return false;
  return twattila::dlaa_bridge::Prepare(device, use.width, use.height, Guides(), use.ray_tracing, use.frame_format, use.reflections,
                                        use.upscaler - 1, use.frame_backend,
                                        0u, use.ray_reconstruction != 0 && use.reflection_distance_hint);
}

// NVIDIA's own render size for `mode` (dlaa_bridge::RENDER_SIZES_*; RENDER_SIZES_MODES: none) at the output's size; none: FSR,
// XeSS, or NGX has not answered yet (AskOptimalSize). [NV: DLSS Programming Guide 3.2.1; Ray Reconstruction's: DLSS-RR Integration Guide 3.2]
inline std::optional<std::array<uint32_t, 2>> OptimalSize(uint32_t mode) {
  const BridgeUse use = Use();
  if (mode >= twattila::dlaa_bridge::RENDER_SIZES_MODES || use.upscaler != twattila::dlaa_bridge::UPSCALER_DLSS + 1) return std::nullopt;
  const auto sizes = twattila::dlaa_bridge::NgxRenderSizes(internal::SizesFeature(use));
  if (!sizes || (*sizes)[mode].width == 0) return std::nullopt;
  return std::array<uint32_t, 2>{(*sizes)[mode].width, (*sizes)[mode].height};
}

// Asks NGX for the render sizes `mode` needs, before each evaluation until they are known (nothing else asks in these
// add-ons). True: this frame stays the game's, so no DLSS feature is made at a size the answer changes, as Attila's
// (anti_aliasing.hpp EvaluateScene) [NV: DLSS Programming Guide 3.2, steps 3 to 5: the optimal settings, then the feature].
// A helper without an answer after ASKS frames: the mode's share stays.
inline bool AskOptimalSize(ID3D11DeviceContext* context, uint32_t mode) {
  const BridgeUse use = Use();
  if (mode >= twattila::dlaa_bridge::RENDER_SIZES_MODES || use.upscaler != twattila::dlaa_bridge::UPSCALER_DLSS + 1
      || !twattila::dlaa_bridge::HelperAnswers()) {
    return false;
  }
  const auto feature = internal::SizesFeature(use);
  if (twattila::dlaa_bridge::NgxRenderSizes(feature)) return false;
  constexpr uint32_t ASKS = 120;  // anti_aliasing.hpp NGX_SIZE_ASKS
  static std::array<uint32_t, 2> asked_size = {};
  static std::array<uint32_t, twattila::dlaa_bridge::RENDER_SIZES_FEATURES> asks = {};
  const std::array<uint32_t, 2> size = {use.width, use.height};
  if (std::exchange(asked_size, size) != size) {
    asks = {};
  }
  if (asks[feature] >= ASKS) return false;
  twattila::dlaa_bridge::AskRenderSizes(context, 1u << feature);
  // Counted by the sizes, as Attila's: the helper also answers without them (Ray Reconstruction's device refused for now or
  // lost). Not while it still opens (seconds to minutes after a driver update).
  if (!twattila::dlaa_bridge::Opening() && !twattila::dlaa_bridge::NgxRenderSizes(feature) && ++asks[feature] == ASKS) {
    renodx::utils::log::w("[Unreal] NGX gave no render sizes: the mode's share of the screen is drawn.");
  }
  if (const auto answer = OptimalSize(mode)) {
    renodx::utils::log::i("[Unreal] NVIDIA's own render size at ", size[0], "x", size[1], ": ", (*answer)[0], "x", (*answer)[1], ".");
  }
  return true;
}

}  // namespace talesofarise::upscaling
