/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <mutex>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../talesofarise_dlss/native_state.hpp"
#include "../talesofarise_dlss/ue_light_bounce.hpp"
#include "../talesofarise_dlss/ue_screen_space_shadows.hpp"
#include "./contact_shadows.hpp"
#include "./sun_light.hpp"

// Bend's screen-space shadows and GT-VBGI (on by default since ATN's 2026-11-16; Tales of Arise's Unreal port of the Total War games' passes:
// talesofarise_dlss/ue_screen_space_shadows.hpp, ue_light_bounce.hpp) at the sun's deferred light draw (the light
// rectangle vs 0x7C21DA11: the View at ps b0, the light's FDeferredLightUniformStruct at ps b1, the scene depth at t1,
// G-buffer A-C at t2-t4, the light attenuation at t8). Bend before the draw, its occlusion into the attenuation by
// the rule that light has for Unreal's contact shadows (ue_sss_apply); Unreal's own
// contact shadows (contact_shadows.hpp) off while it runs. GT-VBGI after the draw, once a frame: from the scene colour
// as the sun left it (the draw's target), added into it x the diffuse colour. In the add-on's own context state.
namespace expeditionsrome::dlss::ue_effects {

using Microsoft::WRL::ComPtr;

struct Settings {
  twattila::screen_space_shadows::Settings shadows;  // off: none
  LightBounceConstants bounce = {};                   // strength 0: none
  bool denoise = false;
  float render_share = 1.f;  // the render size over the output's
};

namespace internal {

struct State {
  std::mutex mutex;
  Settings settings;
  uint64_t frame = 0;
  uint64_t bounce_frame = UINT64_MAX;
  ComPtr<ID3D11Device> device;
  bool failed = false;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> apply_shadows;
  std::array<UINT, 2> render_size = {};
  sun_light::KeptView<ID3D11ShaderResourceView> scene_view;  // the scene colour's; let go at a new render size
};
static State state;

// After the sun's light draw: GT-VBGI from its target (the scene colour), once a frame (a second directional light's
// draw would turn its history over again).
template <typename Context>
void OnSunLit(Context& command, const void*) {
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  ComPtr<ID3D11DeviceContext1> context1;
  if (context == nullptr || FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
  ComPtr<ID3D11RenderTargetView> target;
  context->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  sun_light::Constants constants;
  if (!target || !sun_light::ReadConstants(context1.Get(), &constants)) return;
  ComPtr<ID3D11Resource> scene;
  target->GetResource(scene.GetAddressOf());
  const sun_light::Inputs inputs = sun_light::ReadInputs(context);
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  const std::unique_lock lock(state.mutex);
  if (state.bounce_frame == state.frame || state.device != device) return;
  state.bounce_frame = state.frame;
  auto* scene_view = sun_light::SourceOf(device.Get(), scene.Get(), &state.scene_view);
  if (scene_view == nullptr) return;
  talesofarise::ue_light_bounce::Apply(context, {
                                                    .light = scene_view,
                                                    .depth = inputs[sun_light::DEPTH].Get(),
                                                    .gbuffer_a = inputs[sun_light::GBUFFER_A].Get(),
                                                    .gbuffer_b = inputs[sun_light::GBUFFER_B].Get(),
                                                    .gbuffer_c = inputs[sun_light::GBUFFER_C].Get(),
                                                    .view = constants[0],
                                                    .render_size = state.render_size,
                                                },
                                       state.settings.bounce, state.settings.denoise, target.Get());
}

}  // namespace internal

// The sun's deferred light draw: Bend's occlusion into its light attenuation before it, GT-VBGI after it.
constexpr auto OnLightRectangle = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using internal::state;
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  ComPtr<ID3D11DeviceContext1> context1;
  sun_light::Constants constants;
  if (context == nullptr || FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))
      || !sun_light::ReadConstants(context1.Get(), &constants)) {
    return {};
  }
  const sun_light::Inputs inputs = sun_light::ReadInputs(context);
  D3D11_VIEWPORT viewport = {};
  UINT viewports = 1;
  context->RSGetViewports(&viewports, &viewport);
  const std::array<UINT, 2> render_size = {static_cast<UINT>(viewport.Width), static_cast<UINT>(viewport.Height)};
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());

  const std::unique_lock lock(state.mutex);
  const bool shadows = state.settings.shadows.enabled;
  const bool bounce = state.settings.bounce.strength > 0.f;
  if ((!shadows && !bounce) || viewports == 0 || render_size[0] == 0 || render_size[1] == 0 || !inputs[sun_light::DEPTH]) return {};
  if (state.device != device) {
    state.device = device;
    state.scene_view = {};
    state.failed = !talesofarise::dlss::MakeContextState(device.Get(), &state.private_state)
                   || FAILED(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr,
                                                        state.full_screen.ReleaseAndGetAddressOf()))
                   || FAILED(device->CreatePixelShader(__ue_sss_apply.data(), __ue_sss_apply.size(), nullptr,
                                                       state.apply_shadows.ReleaseAndGetAddressOf()));
    if (state.failed) renodx::utils::log::w("[Rome sun light] Could not create its shaders: no screen-space shadows, no GT-VBGI.");
  }
  if (state.failed) return {};
  if (state.render_size != render_size) {
    state.render_size = render_size;
    state.scene_view = {};
  }

  // Bend's occlusion into the attenuation (its shader reads a copy of the game's).
  if (shadows && inputs[sun_light::GBUFFER_B] && inputs[sun_light::GBUFFER_E] && contact_shadows::Prepare(device.Get())) {
    auto* target = sun_light::OpenAttenuation(context, inputs[sun_light::ATTENUATION].Get(), render_size);
    ID3D11ShaderResourceView* occlusion =
        (target != nullptr) ? talesofarise::ue_screen_space_shadows::Compute(context, {.depth = inputs[sun_light::DEPTH].Get(),
                                                                                       .sun = constants[1],
                                                                                       .view = constants[0],
                                                                                       .render_share = state.settings.render_share},
                                                                             state.settings.shadows)
                            : nullptr;
    if (occlusion != nullptr) {
      const talesofarise::dlss::ContextStateScope scope(context1.Get(), state.private_state.Get());
      const D3D11_VIEWPORT render_viewport = {.Width = viewport.Width, .Height = viewport.Height, .MaxDepth = 1.f};
      const std::array<ID3D11ShaderResourceView*, 5> views = {sun_light::attenuation.copy_view.Get(), inputs[sun_light::DEPTH].Get(),
                                                              inputs[sun_light::GBUFFER_B].Get(), inputs[sun_light::GBUFFER_E].Get(), occlusion};
      context1->OMSetRenderTargets(1, &target, nullptr);
      context1->OMSetBlendState(sun_light::attenuation.replace.Get(), nullptr, UINT_MAX);
      context1->RSSetViewports(1, &render_viewport);
      context1->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context1->VSSetShader(state.full_screen.Get(), nullptr, 0);
      context1->PSSetShader(state.apply_shadows.Get(), nullptr, 0);
      context1->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
      for (UINT slot = 0; slot < constants.size(); ++slot) {
        ID3D11Buffer* buffer = constants[slot].buffer.Get();
        context1->PSSetConstantBuffers1(slot, 1, &buffer, &constants[slot].first, &constants[slot].count);
      }
      context1->Draw(3, 0);
      sun_light::attenuation.written = true;
    }
  }
  if (!bounce) return {};
  return {.post_callback = internal::OnSunLit<Context>};
};

// Every present, a new frame: Bend's settings (off: none), GT-VBGI's sliders (strength 0: none; the noise turns with the
// frame) and the render share.
inline void Update(const twattila::screen_space_shadows::Settings& shadows, const twattila::light_bounce::Sliders& gi, float render_share) {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  ++state.frame;
  state.settings = {
      .shadows = shadows,
      .bounce = talesofarise::ue_light_bounce::ConstantsOf(gi, state.frame),
      .denoise = (gi.denoise != 0.f),
      .render_share = render_share,
  };
}

// The game's device is going away: the add-on's objects on it with it.
inline void Release(ID3D11Device* device) {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  talesofarise::ue_screen_space_shadows::Release(device);
  talesofarise::ue_light_bounce::Release(device);
  if (state.device.Get() == device) {
    state.device.Reset();
    state.private_state.Reset();
    state.full_screen.Reset();
    state.apply_shadows.Reset();
    state.render_size = {};
    state.scene_view = {};
    state.bounce_frame = UINT64_MAX;
    state.failed = false;
  }
}

}  // namespace expeditionsrome::dlss::ue_effects
