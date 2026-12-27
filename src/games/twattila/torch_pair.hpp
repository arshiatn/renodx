/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// The torches' light with NVIDIA's NRD, without Ray Reconstruction (R-2412; dlaa_bridge.h RT_DI_NRD, RT_DI_BEFORE_BOUNCE): the torches'
// request goes before the Light Bounce's, whose answer holds their matte light, and the torch draw adds the shine. What the add-on's
// three files of it share: the sun draw it starts at, and what each frame's torch draws have to do after its Light Bounce.
// [NV: RTXDI FullSample fdbd9b3 SceneRenderer.cpp:1131-1135 (direct light, then the paths', then the denoiser), CompositingPass.hlsl:98-106
// (matte and shine added in one pass); KickstartRT's demo KickStart_Composite_cs.hlsl:73-94 (each light added for itself, a missing one left out)]
// [OURS OP-456: the order alone, the matte sum at the game's sun draw and the shine at its torch draw; so a frame whose Light Bounce
// misses, or shows the last one once more, needs a rule for each half of the torches' light]

#include <d3d11.h>

#include <array>
#include <cstdint>

namespace twattila::torch_pair {

// The sun draw a host's Light Bounce is traced at. Its targets are off by then, so what the torches' pack reads is handed on; the sky's
// cube too, whose slot each game's draw has elsewhere.
struct SunDraw {
  ID3D11DepthStencilView* depth_stencil = nullptr;  // null: a host without the torches' pack
  std::array<ID3D11ShaderResourceView*, 3> channels = {};  // the G-buffer's channels 1 to 3
  ID3D11ShaderResourceView* sky = nullptr;  // the sky's cube the game's draw reads itself
  float strength = 1.f;  // the Light Bounce's Strength, which this draw puts on the bounce
  // N where the host's history keeps N / (N + 1) of itself each frame (19: 0.95).
  float history_frames = 19.f;
  // One frame without the rays' bounce leaves nothing of it in the host's history (without Ray Reconstruction, under which every host's
  // history is the last frame alone).
  bool forgets_rays = false;
};

// What this frame's torch draws do.
enum class TorchLight : uint8_t {
  OWN,      // the draw sends the torches' request itself and adds what comes back
  SHINE,    // the bounce on screen holds the torches' matte light: the draw adds rt_di_light, their shine
  NOTHING,  // it holds it, and there is no shine to add
  GAME,     // the game's own torch light: no mask, nothing added
};

struct Bounce {
  bool asked = false;         // this frame's trace took the torches: their mask words are 0
  bool tried = false;         // their request was tried before this Light Bounce
  bool sent = false;          // and went out
  bool answered = false;      // the Light Bounce's own request went out after it
  bool shown_summed = false;  // the bounce this frame shows holds torches' matte light
};

constexpr TorchLight AfterBounce(const Bounce& bounce) {
  if (!bounce.asked) return TorchLight::OWN;  // the game lights them, and the draw knows
  if (bounce.shown_summed) {
    // Without a request the textures still hold the last frame's shine, the kept bounce's own.
    return (bounce.sent ? bounce.answered : !bounce.tried) ? TorchLight::SHINE : TorchLight::NOTHING;
  }
  return bounce.tried ? TorchLight::GAME : TorchLight::OWN;
}

}  // namespace twattila::torch_pair
