/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <utility>

#include <include/reshade.hpp>

#include "../../mods/shader.hpp"
#include "../../utils/command_action.hpp"
#include "../../utils/log.hpp"
#include "./anti_aliasing.hpp"
#include "./view_share.hpp"

// The bloom's bright pass over every pixel of the lit scene, a test switch for a picture pair: RENODX_TW_TEST_BLOOM_PIXELS=1, read once
// when the add-on starts. Unset, as players get it, nothing here is hooked and the bright pass has its own shader's bytes.
// The game shrinks the scene to 256 x 256 with nine taps a texel (0x781681E4, its auto exposure reads the result too) and takes the
// bright part of that: at 4K 24% of the pixels are read, and a small lamp comes and goes as the camera moves. NVIDIA's forest sample
// takes the bright part and the cap of each full-size pixel first, then the block's mean [NV: dx12_forest_ray_tracing
// shaders/postprocess/compositing.comp.hlsl:629-690]: here at the bright pass, whose shader reads the scene at t2 (bloom00_0xCB39FE73
// with BLOOM_EVERY_PIXEL). The game's own shrink stays, and with it the exposure.
namespace twattila::bloom_every_pixel {

constexpr uint32_t BRIGHT_PASS_SHADER = 0xCB39FE73;
constexpr UINT SHRUNK_SLOT = 1;  // the bright pass': the shrunk scene
constexpr UINT SCENE_SLOT = 2;   // free in the game's shader

// The switch.
static bool asked = false;

namespace internal {

// The scene as the shrink read it: the upscaler's result where that runs before the tone mapper.
struct Scene {
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
  std::array<float, 4> share = {1.f, 1.f, 1.f, 1.f};  // render_scale.hlsli's
  Microsoft::WRL::ComPtr<ID3D11Resource> shrunk;      // what the shrink writes
};

struct State {
  std::shared_mutex mutex;
  Scene scene;
  bool logged = false;
};
static State state;

struct GameBindings {
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
  Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
};

constexpr auto OnBrightPassDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Microsoft::WRL::ComPtr;
  auto* native = anti_aliasing::internal::ImmediateContext(command.cmd_list);
  if (native == nullptr) return {};
  Scene scene;
  {
    const std::unique_lock lock(state.mutex);
    scene = std::exchange(state.scene, {});
  }
  ComPtr<ID3D11ShaderResourceView> shrunk;
  native->PSGetShaderResources(SHRUNK_SLOT, 1, shrunk.GetAddressOf());
  ComPtr<ID3D11Resource> read;
  if (shrunk) shrunk->GetResource(read.GetAddressOf());
  // Another view's bright pass: no scene at t2, the shader then reads the shrunk one as without the switch.
  if (read != scene.shrunk) scene.view.Reset();
  auto game = std::make_unique<GameBindings>();
  native->PSGetShaderResources(SCENE_SLOT, 1, game->view.GetAddressOf());
  native->PSGetConstantBuffers(view_share::internal::SLOT, 1, game->constants.GetAddressOf());
  native->PSSetShaderResources(SCENE_SLOT, 1, scene.view.GetAddressOf());
  // After view_share's own callback on this draw, which knows only the frame's share.
  view_share::internal::Bind(native, scene.share, reshade::api::pipeline_stage::pixel_shader);
  if (scene.view && !std::exchange(state.logged, true)) {
    renodx::utils::log::i("[Total War] Bloom: the bright pass has the whole scene; the HDR modes read every pixel of it (RENODX_TW_TEST_BLOOM_PIXELS).");
  }
  return {.post_data = game.release(), .finalize_callback = [](Context& drawn, const void* data) {
            const std::unique_ptr<const GameBindings> bindings(static_cast<const GameBindings*>(data));
            auto* context = anti_aliasing::internal::ImmediateContext(drawn.cmd_list);
            context->PSSetShaderResources(SCENE_SLOT, 1, bindings->view.GetAddressOf());
            context->PSSetConstantBuffers(view_share::internal::SLOT, 1, bindings->constants.GetAddressOf());
          }};
};

}  // namespace internal

// Before the addon's shaders are handed over: `code` in the bright pass' place while the switch is on.
inline void SetUp(renodx::mods::shader::CustomShaders* custom_shaders, std::span<const uint8_t> code) {
  std::array<wchar_t, 4> value = {};
  asked = GetEnvironmentVariableW(L"RENODX_TW_TEST_BLOOM_PIXELS", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == L'1';
  if (asked) (*custom_shaders)[BRIGHT_PASS_SHADER].code = code;
}

// At the game's shrink of `scene`, as it is bound for that draw.
inline void Keep(ID3D11DeviceContext* native, const Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& scene) {
  using Microsoft::WRL::ComPtr;
  internal::Scene kept = {.view = scene};
  // Below 100% cb12 is this draw's: the frame's share, or 1 with the upscaler's result.
  if (view_share::internal::frame_share_x.load(std::memory_order_relaxed) != 0.f) {
    const std::shared_lock lock(view_share::internal::runtime.mutex);
    kept.share = view_share::internal::runtime.uploaded;
  }
  ComPtr<ID3D11RenderTargetView> target;
  native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  if (target) target->GetResource(kept.shrunk.GetAddressOf());
  const std::unique_lock lock(internal::state.mutex);
  std::swap(internal::state.scene, kept);
}

inline void Install() {
  if (!asked) return;
  renodx::utils::command_action::Register(
      internal::OnBrightPassDraw, {.shader_hash = BRIGHT_PASS_SHADER, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
}

inline void Uninstall() {
  if (!asked) return;
  renodx::utils::command_action::Unregister(internal::OnBrightPassDraw);
  const std::unique_lock lock(internal::state.mutex);
  internal::state.scene = {};
}

inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  const std::unique_lock lock(internal::state.mutex);
  internal::state.scene = {};
}

}  // namespace twattila::bloom_every_pixel
