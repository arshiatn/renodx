/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Path-Traced Torch Light (PT DI's add-on half, designs d_s8_1205.md Rev 3 sections 3.2-3.6): at the frame's first
// main-view point-light draw (pre), after the game's decals wrote the G-buffer's channels 1-3 for the last time, the
// add-on clears both DI textures, packs the light surface from the draw's own channel views and the stencil the lights
// test (rt_light_surface: the game's own depth-stencil copy where the host proves it, LightDraw::stencil_copy, else a
// copy of the add-on's made there), sends the DI request (the helper's RTXDI passes write the DI textures), then adds
// the DI light into the game's point-light accumulation at the first main-view slm draw (rt_di_composite). Everything it
// binds is put back after. A frame that asked and gets no DI light keeps the game's own lights: OnLightDraw says so at
// that draw, before the game lights anything with the trace's mask (dark where DI was to light).
// The core below holds no ReShade or command_action type, so test\tw_torch_di runs this code itself: the host's light
// draw callback (rt_scene / addon wiring, S8's host half) passes each light draw in with the bridge's DI request
// (`request_di`), and asks AskRefusal before each scene request.
// [OURS: a D3D11 game lights its torches in its own light-volume draws, a renderer RTXDI has no form of] the light
// surface and the composite as passes at those draws; RTXDI's own renderer shades from its G-buffer and adds the light in
// its one compositing pass (spec:rtxdi@fdbd9b3 Samples/FullSample/Shaders/LightingPasses/DI/ShadeSamples.hlsl:87,
// CompositingPass.hlsl:100).
// ours: the clears before the request: the helper answers rt_di_ok a request later, after the composite, so a frame
// the helper did not light must hold 0 in both textures (d_s8_1205.md 1.3).

#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <utility>

#include <embed/shaders.h>

#include "../../utils/log.hpp"
#include "./dlaa_bridge.h"
#include "./torch_pair.hpp"

namespace twattila::torch_di {

using Microsoft::WRL::ComPtr;

// Attila's highdef slm point-light shaders (test\tw_point_light's table: smooth and linear, unshadowed and the
// point-shadowed builds; rt_scene.hpp POINT_LIGHT_SHADERS, POINT_SHADOW_LIGHT_SHADERS): the composite's draws.
inline constexpr std::array<uint32_t, 10> SLM_HIGHDEF_SHADERS = {0x6426B042, 0x593989DE, 0xC15B836C, 0x2F02F050, 0xD0F7E8B9,
                                                                 0x181545DF, 0x463D51CA, 0xD18997A5, 0xD17728DD, 0xE48A600D};
// Its lowdef ones (slm and skinlm): the game saturates their light after the SSAO, which an added DI light cannot
// reproduce, and the bridge sends no lowdef light (dlaa_bridge.h RT_DI_LIGHTS), so a frame that may draw one asks no DI.
inline constexpr std::array<uint32_t, 20> LOWDEF_SHADERS = {
    0x89FF812E, 0xFD3BF1A8, 0xB8F368CF, 0xC9E4E52D, 0x80A99678, 0xC499C463, 0x3DD3CC25, 0xEA5A7C4F, 0x27D78FB0, 0xA932AFD8,
    0x0CF2D4D9, 0xA7D5B0B1, 0xBB678513, 0x194C988B, 0x819D9051, 0xB5C224DF, 0xA2EDBD29, 0x490DFC4B, 0x134C5AA8, 0x5C3798EA};
// The slm ones among them, and the composite's draws too with real torches, whose lowdef light has no such limit.
inline constexpr std::array<uint32_t, 10> SLM_LOWDEF_SHADERS = {0x89FF812E, 0xB8F368CF, 0xC499C463, 0xEA5A7C4F, 0xA932AFD8,
                                                                0xA7D5B0B1, 0x194C988B, 0xB5C224DF, 0x490DFC4B, 0x5C3798EA};
// Frames after a lowdef draw without an ask: the lights' lag + 1 (designs d_d16_1205.md 1.1 "Lag": a light drawn at
// frame F-3 is picked at F+1's trace, 4 frames), so no light a lowdef draw drew can still be in a DI request's list.
inline constexpr uint64_t LOWDEF_FRAMES = 5;
inline constexpr uint64_t NO_FRAME = UINT64_MAX;
// The composite's own pixel shader slots (rt_di_composite: t40 / t41 the DI textures; rt_di_composite_parts: t42 the light surface too).
inline constexpr UINT DI_LIGHT_SLOT = 40;

// The set's three textures (dlaa_bridge Prepare's when the row asks; dlaa_bridge.h's RT_DI_LIGHTS rules): the light
// surface's unordered access view, the two DI textures' (the clears) and their shader views (the composite), and the sun's share of each pixel with its colour
// (dlaa_bridge.h RT_DI_SUN; null: not in the set).
struct SetViews {
  ID3D11UnorderedAccessView* light_surface = nullptr;
  std::array<ID3D11UnorderedAccessView*, 2> di_light_uavs = {};
  std::array<ID3D11ShaderResourceView*, 2> di_light_views = {};
  std::array<ID3D11UnorderedAccessView*, 2> sun_share_uavs = {};
  ID3D11ShaderResourceView* light_surface_view = nullptr;  // read with LightDraw::parts alone
};

// One point-light or sun draw as the host sees it (pre callback).
struct LightDraw {
  uint32_t shader_hash = 0;
  uint64_t frame = 0;
  bool main_view = false;
  bool asked = false;  // this frame's scene request carried RT_DI_LIGHTS for its torches
  bool sun_asked = false;  // it carried RT_DI_SUN
  // A sun draw's: this frame's trace went out with the unified mode, so the draw's targets have the set's size and are worth a check.
  bool sun_checks = false;
  bool low_definition = false;  // a sun draw's (light_bounce::SunDraw)
  UINT channel_slot = 0;  // where the draw's G-buffer channels 1-3 begin
  bool torch_real = false;  // Settings::torch_real in effect
  // The torches' light is asked in its two parts (dlaa_bridge.h RT_DI_PARTS). Not for a request before the Light Bounce, which takes the matte light.
  bool parts = false;
  // Not a light draw: the end of the main view's sun draws, with the last one's targets, viewport and G-buffer views bound. Real
  // torches light the picture also where the game draws none of them, so the frame's pass and its composite run here.
  bool sun_end = false;
  torch_pair::TorchLight light = torch_pair::TorchLight::OWN;  // what this frame's torch draws do after its Light Bounce
  // AskOnce before the Light Bounce: the sun draw it runs at, its targets off already. Null: the draw's own bindings.
  const torch_pair::SunDraw* sun_draw = nullptr;
  uint32_t render_width = 0;
  uint32_t render_height = 0;
  // [OURS: this D3D11 game keeps its light model in the stencil; RTXDI's surface comes from the renderer's own G-buffer]
  // The game's own copy of a depth-stencil this frame, made after its last stencil write before the lights (the host's
  // proof: the ambient occlusion pass reads it as the scene's depth), and the resource it was copied from (compared
  // only). The pack reads its stencil where that resource is this draw's depth-stencil: no copy of our own then.
  ID3D11Resource* stencil_copy = nullptr;
  const ID3D11Resource* stencil_copy_of = nullptr;
  // Without that copy: the draw's own stencil read where it lies, the game's targets off for the pack's pass, instead of a
  // copy of our own (the host's test switch; NVIDIA's renderer copies no G-buffer either).
  bool live_stencil = false;
};

// Why a frame asks no DI (the host's own reasons, the row, Ray Reconstruction and the set, come first).
enum class Refusal : uint8_t {
  NONE,
  NO_LIGHT_DRAW,  // no main-view slm light draw last frame: no torch in view, or no draw to add the light at
  CHECKS_FAILED,  // last frame's depth-stencil, channel views or own copy failed
  LOWDEF,         // a lowdef light draw within LOWDEF_FRAMES
};

struct State {
  mutable std::shared_mutex mutex;
  // Everything of the light draws' device, `device` (no reference, only compared): let go together (Release).
  struct Objects {
    const ID3D11Device* device = nullptr;
    bool failed = false;  // the shaders and states could not be made on it
    ComPtr<ID3D11ComputeShader> pack;
    ComPtr<ID3D11Buffer> pack_constants;
    ComPtr<ID3D11VertexShader> full_screen;
    ComPtr<ID3D11PixelShader> composite;
    ComPtr<ID3D11PixelShader> composite_parts;  // made at the first request in parts
    ComPtr<ID3D11BlendState> add;
    ComPtr<ID3D11RasterizerState> rasterizer;
    ComPtr<ID3D11DepthStencilState> no_depth;
    std::array<uint32_t, 2> packed_size = {};  // pack_constants' render rect
    // The add-on's copy of the light draw's live depth-stencil and its stencil view, made from `copied_desc` (made again
    // only when the live desc changes, also after a failure).
    ComPtr<ID3D11Texture2D> own_copy;
    ComPtr<ID3D11ShaderResourceView> own_stencil;
    D3D11_TEXTURE2D_DESC copied_desc = {};
    // The game's own copy as last offered (LightDraw::stencil_copy) and its stencil view (null: it does not fit, the own
    // copy serves).
    ComPtr<ID3D11Resource> game_copy;
    ComPtr<ID3D11ShaderResourceView> game_stencil;
    // The light draw's live depth-stencil (LightDraw::live_stencil) and its stencil view (null: it allows none).
    ComPtr<ID3D11Resource> live_depth;
    ComPtr<ID3D11ShaderResourceView> live_stencil;
  } objects;
  bool checks_ok = false;  // the last main-view first light draw's checks
  uint64_t light_frame = NO_FRAME;
  uint64_t slm_frame = NO_FRAME;  // the last main-view slm light draw's (the composite's draw)
  uint64_t lowdef_frame = NO_FRAME;
  uint64_t sun_frame = NO_FRAME;         // the last main-view high-definition sun draw's
  uint64_t sun_lowdef_frame = NO_FRAME;  // the last main-view low-definition one's: no sun in the memory for LOWDEF_FRAMES
  uint64_t composite_frame = NO_FRAME;  // the frame whose DI request was sent: its composite is due (torches asked)
  uint64_t composited_frame = NO_FRAME;
  uint64_t parts_frame = NO_FRAME;  // the frame whose DI request asked the light in its two parts
  uint64_t check_failures = 0;  // main-view first light draws that failed the checks (S-S8 prints it)
  bool any_light_draw = false;  // since the add-on loaded, destroy_device kept (the host's session-end line)
  bool copy_failure_logged = false;
};

// Under the state's lock: the device's objects let go and its light draws forgotten (another device, that device's end, the
// row off, the add-on's unload); asks start again after a light draw that passes the checks.
inline void Release(State* state) {
  state->objects = {};
  state->checks_ok = false;
  state->light_frame = NO_FRAME;
  state->slm_frame = NO_FRAME;
  state->sun_frame = NO_FRAME;
}

// `torch_real`: needs no torch in the view (the checks are run at every frame's sun draws' end) and has no lowdef limit.
[[nodiscard]] inline Refusal AskRefusal(const State& state, uint64_t frame, bool torch_real = false) {
  std::shared_lock lock(state.mutex);
  if (!torch_real && (state.slm_frame == NO_FRAME || state.slm_frame + 1 != frame)) return Refusal::NO_LIGHT_DRAW;
  if (!state.checks_ok) return Refusal::CHECKS_FAILED;
  if (torch_real) return Refusal::NONE;
  // A lowdef draw seen in frame m (after m's own ask): no ask at m+1 .. m+LOWDEF_FRAMES.
  if (state.lowdef_frame != NO_FRAME && frame - state.lowdef_frame <= LOWDEF_FRAMES) return Refusal::LOWDEF;
  return Refusal::NONE;
}

// Whether `frame` may ask the sun into the torches' memory (RT_DI_SUN): a main-view high-definition sun draw last frame, its checks
// passed, and no low-definition one lately (each cuts its light at 1: a share above 1 has no meaning there).
[[nodiscard]] inline bool SunAllowed(const State& state, uint64_t frame) {
  std::shared_lock lock(state.mutex);
  return state.checks_ok && state.sun_frame != NO_FRAME && state.sun_frame + 1 == frame
         && (state.sun_lowdef_frame == NO_FRAME || frame - state.sun_lowdef_frame > LOWDEF_FRAMES);
}

// What a draw's checks found, and what the pack reads then (`passed`).
struct Checked {
  bool passed = false;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DepthStencilView> depth_stencil_view;
  ComPtr<ID3D11Texture2D> depth_stencil;
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> channel_views;
  ComPtr<ID3D11ShaderResourceView> stencil;
  bool from_own = false;   // `stencil` is the own copy's, not made yet
  bool from_live = false;  // `stencil` is the bound depth-stencil's own
};

// Under the state's lock: the draw's device's objects made where they are missing, and the checks of its depth-stencil and
// channel views (State::checks_ok, the next frames' asks).
[[nodiscard]] inline Checked Check(State* state, ID3D11DeviceContext* context, const LightDraw& draw) {
  Checked checked;
  auto& [passed, device, depth_stencil_view, depth_stencil, channel_views, stencil, from_own, from_live] = checked;
  context->GetDevice(device.GetAddressOf());
  auto& objects = state->objects;
  if (objects.device != device.Get()) {
    // This frame's draws are the new device's.
    const uint64_t slm_frame = (state->slm_frame == draw.frame ? draw.frame : NO_FRAME);
    const uint64_t sun_frame = (state->sun_frame == draw.frame ? draw.frame : NO_FRAME);
    Release(state);
    objects.device = device.Get();
    state->slm_frame = slm_frame;
    state->sun_frame = sun_frame;
  }
  if (objects.pack == nullptr && !objects.failed) {
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT,
                                              .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    D3D11_BLEND_DESC add_desc = {};
    add_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE,
                                .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ZERO,
                                .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN
                                                         | D3D11_COLOR_WRITE_ENABLE_BLUE};
    add_desc.IndependentBlendEnable = TRUE;  // targets 1-7 write nothing
    const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE,
                                                   .DepthClipEnable = TRUE};
    const D3D11_DEPTH_STENCIL_DESC no_depth_desc = {.DepthEnable = FALSE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO,
                                                    .DepthFunc = D3D11_COMPARISON_ALWAYS, .StencilEnable = FALSE};
    const bool made =
        SUCCEEDED(device->CreateComputeShader(__rt_light_surface.data(), __rt_light_surface.size(), nullptr,
                                              objects.pack.GetAddressOf()))
        && SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, objects.pack_constants.GetAddressOf()))
        && SUCCEEDED(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr,
                                                objects.full_screen.GetAddressOf()))
        && SUCCEEDED(device->CreatePixelShader(__rt_di_composite.data(), __rt_di_composite.size(), nullptr,
                                               objects.composite.GetAddressOf()))
        && SUCCEEDED(device->CreateBlendState(&add_desc, objects.add.GetAddressOf()))
        && SUCCEEDED(device->CreateRasterizerState(&rasterizer_desc, objects.rasterizer.GetAddressOf()))
        && SUCCEEDED(device->CreateDepthStencilState(&no_depth_desc, objects.no_depth.GetAddressOf()));
    if (!made) {
      objects = {.device = device.Get(), .failed = true};
      renodx::utils::log::w("[Total War] Ray tracing: Path-Traced Torch Light could not create its shaders or states.");
    }
  }

  // The checks (d_s8_1205.md 3.2): the draw's depth-stencil and channel views as the pack reads them.
  const char* failed_check = nullptr;
  if (objects.failed) {
    failed_check = "shaders";
  }
  if (draw.render_width == 0 || draw.render_height == 0) {
    failed_check = "render size";
  }
  if (draw.sun_draw != nullptr) {
    depth_stencil_view = draw.sun_draw->depth_stencil;
  } else {
    context->OMGetRenderTargets(0, nullptr, depth_stencil_view.GetAddressOf());
  }
  ComPtr<ID3D11Resource> depth_resource;
  D3D11_TEXTURE2D_DESC live_desc = {};
  if (depth_stencil_view != nullptr) {
    depth_stencil_view->GetResource(depth_resource.GetAddressOf());
    if (SUCCEEDED(depth_resource.As(&depth_stencil))) {
      depth_stencil->GetDesc(&live_desc);
    }
  }
  // CopyResource copies whole, same-sized, single-sample resources of one typeless group (D3D11.3 5.6.3).
  if (depth_stencil == nullptr || live_desc.Format != DXGI_FORMAT_R24G8_TYPELESS || live_desc.SampleDesc.Count != 1
      || live_desc.ArraySize != 1 || live_desc.Width < draw.render_width || live_desc.Height < draw.render_height) {
    failed_check = "depth-stencil";
  }
  // pointlight00's channel fetch (SampleLevel at the pixel's centre) equals the pack's Load only on one mip of an
  // 8-bit UNORM view, single-sample, at least the render size.
  for (UINT slot = 0; slot < channel_views.size(); ++slot) {
    if (draw.sun_draw != nullptr) {
      channel_views[slot] = draw.sun_draw->channels[slot];
    } else {
      context->PSGetShaderResources(draw.channel_slot + slot, 1, channel_views[slot].GetAddressOf());
    }
    if (channel_views[slot] == nullptr) {
      failed_check = "channel views";
      continue;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
    channel_views[slot]->GetDesc(&view_desc);
    ComPtr<ID3D11Resource> resource;
    channel_views[slot]->GetResource(resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> channel;
    D3D11_TEXTURE2D_DESC channel_desc = {};
    if (SUCCEEDED(resource.As(&channel))) {
      channel->GetDesc(&channel_desc);
    }
    // A TEXTURE2D view is of a single-sample texture (a multisampled one's is TEXTURE2DMS).
    const bool unorm8 = view_desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM || view_desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM;
    if (channel == nullptr || !unorm8 || view_desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D
        || channel_desc.MipLevels != 1 || channel_desc.Width < draw.render_width || channel_desc.Height < draw.render_height) {
      failed_check = "channel views";
    }
  }
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC STENCIL_VIEW = {.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT,
                                                            .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                            .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
  // The game's own copy: of this very depth-stencil and as large (D3D11.3 5.6.3's CopyResource needs both the same);
  // a texture of another format, array or without shader binding gets no stencil view.
  const bool offered = failed_check == nullptr && draw.stencil_copy != nullptr && draw.stencil_copy_of == depth_resource.Get();
  if (offered && objects.game_copy.Get() != draw.stencil_copy) {
    objects.game_copy = draw.stencil_copy;
    objects.game_stencil.Reset();
    ComPtr<ID3D11Texture2D> copy;
    D3D11_TEXTURE2D_DESC copy_desc = {};
    if (SUCCEEDED(objects.game_copy.As(&copy))) {
      copy->GetDesc(&copy_desc);
    }
    if (copy_desc.Width == live_desc.Width && copy_desc.Height == live_desc.Height) {
      device->CreateShaderResourceView(copy.Get(), &STENCIL_VIEW, objects.game_stencil.ReleaseAndGetAddressOf());
    }
    renodx::utils::log::i("[Total War] Ray tracing: Path-Traced Torch Light reads the stencil from ",
                          ((objects.game_stencil != nullptr) ? "the game's own depth copy." : "its own depth copy (the game's does not fit)."));
  }
  const bool from_game = offered && objects.game_stencil != nullptr;
  // Else, with the test switch, the live stencil: not where the output merger holds unordered access views (taking the
  // targets off would drop them).
  if (failed_check == nullptr && !from_game && draw.live_stencil) {
    if (objects.live_depth != depth_resource) {
      objects.live_depth = depth_resource;
      device->CreateShaderResourceView(depth_stencil.Get(), &STENCIL_VIEW, objects.live_stencil.ReleaseAndGetAddressOf());
    }
    std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> output_views = {};
    context->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, static_cast<UINT>(output_views.size()), output_views.data());
    from_live = objects.live_stencil != nullptr;
    for (ID3D11UnorderedAccessView* view : output_views) {
      if (view != nullptr) {
        from_live = false;
        view->Release();
      }
    }
  }
  // Else the own copy: the live desc with shader-resource binding only (no depth-stencil bind: a copy's destination
  // may not be one, D3D11.3 5.6.3), as screen_space_shadows' MakeDepthCopy; its stencil plane's view.
  from_own = !from_game && !from_live;
  if (failed_check == nullptr && from_own && std::memcmp(&objects.copied_desc, &live_desc, sizeof(live_desc)) != 0) {
    objects.copied_desc = live_desc;
    objects.own_copy.Reset();
    objects.own_stencil.Reset();
    D3D11_TEXTURE2D_DESC copy_desc = live_desc;
    copy_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    copy_desc.CPUAccessFlags = 0;
    copy_desc.MiscFlags = 0;
    copy_desc.Usage = D3D11_USAGE_DEFAULT;
    HRESULT created = device->CreateTexture2D(&copy_desc, nullptr, objects.own_copy.GetAddressOf());
    if (SUCCEEDED(created)) {
      created = device->CreateShaderResourceView(objects.own_copy.Get(), &STENCIL_VIEW, objects.own_stencil.GetAddressOf());
    }
    if (FAILED(created)) {
      objects.own_copy.Reset();
      objects.own_stencil.Reset();
      // Its own line: the check line below is taken by the first failure of any check (loads and resizes).
      if (!std::exchange(state->copy_failure_logged, true)) {
        renodx::utils::log::w(std::format("[Total War] Ray tracing: Path-Traced Torch Light could not create its depth-stencil "
                                          "copy ({}x{}, HRESULT 0x{:08X}) (logged once).",
                                          copy_desc.Width, copy_desc.Height, static_cast<uint32_t>(created)));
      }
    }
  }
  if (failed_check == nullptr && from_own && objects.own_stencil == nullptr) {
    failed_check = "depth-stencil copy";
  }
  stencil = (from_game ? objects.game_stencil : (from_live ? objects.live_stencil : objects.own_stencil));
  passed = (failed_check == nullptr);
  state->checks_ok = passed;
  if (failed_check != nullptr && state->check_failures++ == 0) {
    renodx::utils::log::i("[Total War] Ray tracing: Path-Traced Torch Light off from the next frame: a draw's check of the ",
                          failed_check, " failed (logged once).");
  }
  return checked;
}

// Once a frame, at the first draw that comes for it (a sun draw where the sun was asked, or with NRD before its Light Bounce
// (`draw.sun_draw`), else a light draw or the sun draws' end): the checks, and when this frame asked, the own copy, the clears, the pack and the DI request, for the torches, the sun
// or both [NV: RTXDI FullSample LightingPasses.cpp:680-690: one memory for every light, its passes in one go]. Returns true when
// the frame's torches asked and get no DI light.
template <typename RequestDi, typename MarkPass>
[[nodiscard]] bool AskOnce(State* state, ID3D11DeviceContext* context, const LightDraw& draw, const SetViews& set,
                           const RequestDi& request_di, const MarkPass& mark_pass) {
  std::optional<uint32_t> di_flags;
  bool lights_back = false;
  bool parts = false;
  {
    std::unique_lock lock(state->mutex);
    if (state->light_frame != draw.frame) {
      const Checked checked = Check(state, context, draw);
      state->light_frame = draw.frame;
      if (draw.asked || draw.sun_asked) {
        assert(set.di_light_uavs[0] != nullptr && set.di_light_uavs[1] != nullptr);
        ComPtr<ID3D11Device> set_device;
        set.di_light_uavs[0]->GetDevice(set_device.GetAddressOf());
        if (set_device != checked.device) {
          // The set the trace wrote is another device's: neither its textures nor its fence serve this one.
          lights_back = draw.asked;
        } else if (checked.passed) {
          auto& objects = state->objects;
          if (checked.from_own) {
            const auto copy_mark = mark_pass("rt_di_depth_copy");
            context->CopyResource(objects.own_copy.Get(), checked.depth_stencil.Get());
          }
          const auto pack_mark = mark_pass("rt_di_clears_pack");
          constexpr std::array<FLOAT, 4> ZERO = {};
          for (ID3D11UnorderedAccessView* di_light : set.di_light_uavs) {
            context->ClearUnorderedAccessViewFloat(di_light, ZERO.data());
          }
          if (draw.sun_asked) {
            // Below 0: no share came, whatever became of the request (rt_sun_share.cs: the exact ray alone then).
            constexpr std::array<FLOAT, 4> NO_SHARE = {-1.f, -1.f, 0.f, 0.f};
            assert(set.sun_share_uavs[0] != nullptr);
            context->ClearUnorderedAccessViewFloat(set.sun_share_uavs[0], NO_SHARE.data());
            if (set.sun_share_uavs[1] != nullptr) {
              context->ClearUnorderedAccessViewFloat(set.sun_share_uavs[1], ZERO.data());
            }
          }
          if (objects.packed_size != std::array{draw.render_width, draw.render_height}) {
            objects.packed_size = {draw.render_width, draw.render_height};
            const std::array<uint32_t, 4> rect = {draw.render_width, draw.render_height, 0u, 0u};
            context->UpdateSubresource(objects.pack_constants.Get(), 0, nullptr, rect.data(), 0, 0);
          }
          ComPtr<ID3D11ComputeShader> game_shader;
          context->CSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
          std::array<ID3D11ShaderResourceView*, 4> game_views = {};
          context->CSGetShaderResources(0, static_cast<UINT>(game_views.size()), game_views.data());
          ComPtr<ID3D11UnorderedAccessView> game_uav;
          context->CSGetUnorderedAccessViews(0, 1, game_uav.GetAddressOf());
          ComPtr<ID3D11Buffer> game_constants;
          context->CSGetConstantBuffers(0, 1, game_constants.GetAddressOf());

          // The live stencil is a shader's to read only while no target view can write it.
          std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets = {};
          const bool targets_off = checked.from_live && draw.sun_draw == nullptr;
          if (targets_off) {
            context->OMGetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), nullptr);
            context->OMSetRenderTargets(0, nullptr, nullptr);
          }

          const std::array<ID3D11ShaderResourceView*, 4> inputs = {checked.channel_views[0].Get(), checked.channel_views[1].Get(),
                                                                   checked.channel_views[2].Get(), checked.stencil.Get()};
          // The light surface may be null (dlaa_bridge Prepare's RENODX_TW_DI_NO_SURFACE test switch: the pack writes
          // nothing, the helper runs no DI).
          context->CSSetShader(objects.pack.Get(), nullptr, 0);
          context->CSSetConstantBuffers(0, 1, objects.pack_constants.GetAddressOf());
          context->CSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
          context->CSSetUnorderedAccessViews(0, 1, &set.light_surface, nullptr);
          context->Dispatch((draw.render_width + 7) / 8, (draw.render_height + 7) / 8, 1);

          // The game's compute slots back, its unordered access view first (D3D11 drops a view of a resource still
          // bound for writing).
          context->CSSetUnorderedAccessViews(0, 1, game_uav.GetAddressOf(), nullptr);
          context->CSSetShaderResources(0, static_cast<UINT>(game_views.size()), game_views.data());
          for (ID3D11ShaderResourceView* view : game_views) {
            if (view != nullptr) {
              view->Release();
            }
          }
          context->CSSetConstantBuffers(0, 1, game_constants.GetAddressOf());
          context->CSSetShader(game_shader.Get(), nullptr, 0);
          if (targets_off) {
            context->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), checked.depth_stencil_view.Get());
            for (ID3D11RenderTargetView* view : game_targets) {
              if (view != nullptr) {
                view->Release();
              }
            }
          }
          if (draw.parts) {
            parts = objects.composite_parts != nullptr
                    || SUCCEEDED(checked.device->CreatePixelShader(__rt_di_composite_parts.data(), __rt_di_composite_parts.size(), nullptr,
                                                                   objects.composite_parts.ReleaseAndGetAddressOf()));
          }
          di_flags = dlaa_bridge::RT_DI_LIGHTS | (draw.sun_asked ? dlaa_bridge::RT_DI_SUN : 0u) | (parts ? dlaa_bridge::RT_DI_PARTS : 0u);
        } else {
          // The helper's request pair stays whole (dlaa_bridge.h: a DI request follows a trace that asked): flags 0, no pass.
          di_flags = 0u;
        }
      }
    }
  }

  if (di_flags.has_value()) {
    const bool sent = request_di(*di_flags);
    if (sent && *di_flags != 0u) {
      // The composite adds the memory's torches: with the sun alone asked the game's own torches stay lit.
      if (draw.asked) {
        std::unique_lock lock(state->mutex);
        state->composite_frame = draw.frame;
        if (parts) {
          state->parts_frame = draw.frame;
        }
      }
    } else {
      lights_back = draw.asked;
    }
  }
  return lights_back;
}

// A light draw (pre callback, the game's render thread, under the host's lock: no bridge request interleaves). At the
// frame's first main-view light draw, where no sun draw did it: the checks, and when this frame asked, the own copy, the
// clears, the pack and the DI request (`request_di(rt_di_flags)`: true when the request went out, the game's queue waiting on
// the helper); at the frame's first main-view slm draw after a sent request, the composite. Called on every light draw (any view: a
// lowdef draw in any view stops the next asks). `mark_pass(name)` returns a scope object around each own pass (the
// host's pass_timing::OwnPass, with the profile's part timer around the copy and the clears + pack; the tests' no-op).
// Returns true when this frame asked and gets no DI light (the checks failed, the request did not go out): the host takes
// the trace's mask off this draw and the frame's later ones, so the game's own lights come back whole.
// [OURS: the helper's answer to a request it takes comes a request later: a frame whose passes fail in the helper after
// that is known one frame late.]
template <typename RequestDi, typename MarkPass>
[[nodiscard]] bool OnLightDraw(State* state, ID3D11DeviceContext* context, const LightDraw& draw, const SetViews& set,
                               const RequestDi& request_di, const MarkPass& mark_pass) {
  const bool slm = std::ranges::find(SLM_HIGHDEF_SHADERS, draw.shader_hash) != SLM_HIGHDEF_SHADERS.end()
                   || (draw.torch_real && std::ranges::find(SLM_LOWDEF_SHADERS, draw.shader_hash) != SLM_LOWDEF_SHADERS.end());
  {
    std::unique_lock lock(state->mutex);
    state->any_light_draw = true;
    if (std::ranges::find(LOWDEF_SHADERS, draw.shader_hash) != LOWDEF_SHADERS.end()) {
      state->lowdef_frame = draw.frame;
    }
    if (!draw.main_view) return false;
    if (slm) {
      state->slm_frame = draw.frame;
    }
  }
  const bool lights_back = AskOnce(state, context, draw, set, request_di, mark_pass);

  if (!slm && !draw.sun_end) return lights_back;
  std::unique_lock lock(state->mutex);
  const auto& objects = state->objects;
  // A sent request needs an ask, and an ask a prior light draw that passed the checks (the objects included); a device changed since
  // may have none.
  const bool due = objects.composite != nullptr
                   && (draw.light == torch_pair::TorchLight::OWN ? state->composite_frame == draw.frame : draw.light == torch_pair::TorchLight::SHINE);
  if (!due) return lights_back;
  if (state->composited_frame == draw.frame) return false;
  state->composited_frame = draw.frame;
  const bool parts = state->parts_frame == draw.frame && draw.light == torch_pair::TorchLight::OWN;
  const auto composite_mark = mark_pass("rt_di_composite");

  // The game's state the composite changes, put back after (the draw's targets and viewport stay bound: the composite
  // draws with them).
  ComPtr<ID3D11VertexShader> game_vertex_shader;
  context->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11InputLayout> game_layout;
  context->IAGetInputLayout(game_layout.GetAddressOf());
  D3D11_PRIMITIVE_TOPOLOGY game_topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  context->IAGetPrimitiveTopology(&game_topology);
  ComPtr<ID3D11RasterizerState> game_rasterizer;
  context->RSGetState(game_rasterizer.GetAddressOf());
  ComPtr<ID3D11DepthStencilState> game_depth_state;
  UINT game_stencil_reference = 0;
  context->OMGetDepthStencilState(game_depth_state.GetAddressOf(), &game_stencil_reference);
  ComPtr<ID3D11BlendState> game_blend;
  std::array<FLOAT, 4> game_blend_factor = {};
  UINT game_sample_mask = 0;
  context->OMGetBlendState(game_blend.GetAddressOf(), game_blend_factor.data(), &game_sample_mask);
  ComPtr<ID3D11PixelShader> game_pixel_shader;
  context->PSGetShader(game_pixel_shader.GetAddressOf(), nullptr, nullptr);
  const std::array<ID3D11ShaderResourceView*, 3> own_views = {set.di_light_views[0], set.di_light_views[1], set.light_surface_view};
  std::array<ID3D11ShaderResourceView*, own_views.size()> game_views = {};
  const UINT view_count = (parts ? 3 : 2);
  context->PSGetShaderResources(DI_LIGHT_SLOT, view_count, game_views.data());

  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(objects.full_screen.Get(), nullptr, 0);
  context->RSSetState(objects.rasterizer.Get());
  context->OMSetDepthStencilState(objects.no_depth.Get(), 0);
  context->OMSetBlendState(objects.add.Get(), nullptr, 0xFFFFFFFF);
  const auto& composite = (parts ? objects.composite_parts : objects.composite);
  context->PSSetShader(composite.Get(), nullptr, 0);
  context->PSSetShaderResources(DI_LIGHT_SLOT, view_count, own_views.data());
  context->Draw(3, 0);

  context->PSSetShaderResources(DI_LIGHT_SLOT, view_count, game_views.data());
  for (ID3D11ShaderResourceView* view : game_views) {
    if (view != nullptr) {
      view->Release();
    }
  }
  context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
  context->OMSetBlendState(game_blend.Get(), game_blend_factor.data(), game_sample_mask);
  context->OMSetDepthStencilState(game_depth_state.Get(), game_stencil_reference);
  context->RSSetState(game_rasterizer.Get());
  context->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(game_topology);
  context->IASetInputLayout(game_layout.Get());
  return false;
}

// A sun draw (pre callback, as OnLightDraw): the pass that puts the sun's share into the game's sun draw needs the request before
// the frame's first one. A frame that asked no sun runs the checks alone, so that the next one may ask (by day no light draw
// would). Returns as OnLightDraw.
template <typename RequestDi, typename MarkPass>
[[nodiscard]] bool OnSunDraw(State* state, ID3D11DeviceContext* context, const LightDraw& draw, const SetViews& set,
                             const RequestDi& request_di, const MarkPass& mark_pass) {
  {
    std::unique_lock lock(state->mutex);
    if (draw.main_view && draw.low_definition) {
      state->sun_lowdef_frame = draw.frame;
    }
    if (!draw.main_view || draw.low_definition) return false;
    const bool first = std::exchange(state->sun_frame, draw.frame) != draw.frame;
    if (!draw.sun_asked) {
      if (first && draw.sun_checks) {
        // Its verdict is State::checks_ok.
        [[maybe_unused]] const Checked checked = Check(state, context, draw);
      }
      return false;
    }
  }
  return AskOnce(state, context, draw, set, request_di, mark_pass);
}

}  // namespace twattila::torch_di
