/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <span>
#include <vector>

#include <include/reshade.hpp>

#include "../twattila/dlaa_bridge.hpp"
#include "./frame_trace.hpp"
#include "./native_state.hpp"

// The objects' motion for the rays' denoisers and the paths' reuse (dlaa_bridge::RT_SCENE_TRACE_MOTION) in the Unreal games
// whose velocity pass runs before the add-on's trace (Tales of Arise, Expeditions: Rome): the bridge's motion written at the
// trace, by the shader and in the form the upscaler's is written in later in the frame (the games' prepare shaders): NRD's
// IN_MV [NV: NRD README.md IN_MV "old = new + MV", non-jittered, the surface's]. Without it the helper makes the camera's
// motion alone from the depth, and a walking character's shadow and reflection smear.
// The velocity target has no pass of its own to know it by: it is the one RG16_UNORM texture of the scene depth's size the
// game cleared since the last present. None (no temporal anti-aliasing: Unreal draws no velocity) or two of them: the camera's.
namespace talesofarise::dlss::trace_motion {

using Microsoft::WRL::ComPtr;

// Where a game's View (its uniform buffer's rows) has its cameras.
struct ViewRows {
  uint32_t translated_world_to_clip;
  uint32_t pre_view_translation;
  uint32_t previous_translated_world_to_clip;
  uint32_t previous_pre_view_translation;
  uint32_t clip_to_previous_clip;
  uint32_t temporal_aa_jitter;
};

namespace internal {

// TranslatedWorldToClip and PreViewTranslation, as the View has them.
using Camera = std::array<float, 19>;

struct State {
  std::mutex mutex;
  std::span<const uint8_t> prepare_code;
  uint64_t frame = 1;
  // The RG16_UNORM textures cleared since the last present.
  std::vector<ComPtr<ID3D11Texture2D>> cleared;
  // This frame's trace (Note).
  uint64_t noted_frame = UINT64_MAX;
  ComPtr<ID3D11ShaderResourceView> depth;
  std::array<std::array<float, 4>, 4> clip_to_previous = {};
  std::array<float, 2> pixel_jitter = {};
  std::array<UINT, 2> render_size = {};
  bool camera_joined = false;  // the last trace was the last frame's, and the View's previous camera is its camera
  Camera camera = {};
  // The last frame whose motion was written.
  uint64_t written_frame = UINT64_MAX;
  // On `device`.
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11ComputeShader> prepare;
  ComPtr<ID3D11Buffer> constants;
};
static State state;

inline bool OnClearRenderTargetView(reshade::api::command_list*, reshade::api::resource_view view, const float*, uint32_t,
                                    const reshade::api::rect*) {
  auto* target = reinterpret_cast<ID3D11RenderTargetView*>(view.handle);
  if (target == nullptr) return false;
  D3D11_RENDER_TARGET_VIEW_DESC desc = {};
  target->GetDesc(&desc);
  if (desc.Format != DXGI_FORMAT_R16G16_UNORM || desc.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D) return false;
  ComPtr<ID3D11Resource> resource;
  target->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return false;
  const std::unique_lock lock(state.mutex);
  if (std::ranges::find(state.cleared, texture) == state.cleared.end()) {
    state.cleared.push_back(texture);
  }
  return false;
}

// dlaa_bridge::before_trace. RT_SCENE_TRACE_MOTION: the bridge's motion is this frame's, the objects' too. Written once a frame, at
// the first request after its Note. 0: the helper keeps its own camera's motion.
inline uint32_t Write(ID3D11DeviceContext* context) {
  const std::unique_lock lock(state.mutex);
  if (state.written_frame == state.frame) return twattila::dlaa_bridge::RT_SCENE_TRACE_MOTION;
  auto& bridge = twattila::dlaa_bridge::bridge;
  if (state.noted_frame != state.frame || !state.camera_joined || !bridge.motion.uav || state.render_size[0] > bridge.width
      || state.render_size[1] > bridge.height) {
    return 0u;
  }
  ComPtr<ID3D11Resource> depth_resource;
  state.depth->GetResource(depth_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> depth_texture;
  if (FAILED(depth_resource.As(&depth_texture))) return 0u;
  D3D11_TEXTURE2D_DESC depth_desc = {};
  depth_texture->GetDesc(&depth_desc);
  const auto of_the_scene = [&depth_desc](const ComPtr<ID3D11Texture2D>& texture) {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    return desc.Width == depth_desc.Width && desc.Height == depth_desc.Height && (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0;
  };
  if (std::ranges::count_if(state.cleared, of_the_scene) != 1) return 0u;
  ID3D11Texture2D* velocity = std::ranges::find_if(state.cleared, of_the_scene)->Get();

  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  // The games' prepare shaders' b0; nothing after `pixel_jitter` is on here (the colour's copy, Tales' particles, the merge).
  struct PrepareConstants {
    std::array<std::array<float, 4>, 4> clip_to_previous;
    std::array<UINT, 2> extent;
    std::array<float, 2> pixel_jitter;
    std::array<uint32_t, 4> off;
  };
  static_assert(sizeof(PrepareConstants) == 96);
  if (state.device != device) {
    state.device.Reset();
    const D3D11_BUFFER_DESC constants_desc = {
        .ByteWidth = sizeof(PrepareConstants),
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    if (!MakeContextState(device.Get(), &state.private_state)
        || FAILED(device->CreateComputeShader(state.prepare_code.data(), state.prepare_code.size(), nullptr,
                                              state.prepare.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateBuffer(&constants_desc, nullptr, state.constants.ReleaseAndGetAddressOf()))) {
      return 0u;
    }
    state.device = device;
  }
  ComPtr<ID3D11ShaderResourceView> velocity_view;
  ComPtr<ID3D11DeviceContext1> context1;
  if (FAILED(device->CreateShaderResourceView(velocity, nullptr, velocity_view.GetAddressOf()))
      || FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
    return 0u;
  }
  // The helper may still read the bridge's motion for its last frame-generation present.
  twattila::dlaa_bridge::BeforeSharedWrites(context);
  {
    const ContextStateScope scope(context1.Get(), state.private_state.Get());
    const PrepareConstants constants = {
        .clip_to_previous = state.clip_to_previous,
        .extent = state.render_size,
        .pixel_jitter = state.pixel_jitter,
        .off = {},
    };
    context->UpdateSubresource(state.constants.Get(), 0, nullptr, &constants, 0, 0);
    const std::array<ID3D11ShaderResourceView*, 2> inputs = {state.depth.Get(), velocity_view.Get()};
    context->CSSetShader(state.prepare.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, state.constants.GetAddressOf());
    context->CSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
    context->CSSetUnorderedAccessViews(1, 1, bridge.motion.uav.GetAddressOf(), nullptr);
    context->Dispatch((state.render_size[0] + 7) / 8, (state.render_size[1] + 7) / 8, 1);
  }
  state.written_frame = state.frame;
  if (talesofarise::frame_trace::Tracing()) {
    talesofarise::frame_trace::Note("bridge motion written before the trace");
  }
  return twattila::dlaa_bridge::RT_SCENE_TRACE_MOTION;
}

}  // namespace internal

// Right before the frame's trace: what its motion is made from: the scene depth (`depth`, its top-left `render_size` the
// render pixels) and the View's cameras. The View's motion (velocity target, ClipToPrevClip) goes back to its own previous camera:
// the last frame's, its jitter in it, while the world runs. Not at a camera cut (Unreal makes this frame's camera the previous one
// too) and not in a paused world (it keeps the last running frame's camera, dlss_graphics.hpp, and the objects' last motion): the
// helper keeps its own camera's motion there.
inline void Note(ID3D11ShaderResourceView* depth, std::span<const std::array<float, 4>> view, const ViewRows& rows,
                 const std::array<UINT, 2>& render_size) {
  const auto camera_of = [view](uint32_t matrix, uint32_t translation) {
    internal::Camera camera = {};
    std::memcpy(camera.data(), view[matrix].data(), 64);
    std::memcpy(camera.data() + 16, view[translation].data(), 12);
    return camera;
  };
  const internal::Camera camera = camera_of(rows.translated_world_to_clip, rows.pre_view_translation);
  const internal::Camera previous_camera = camera_of(rows.previous_translated_world_to_clip, rows.previous_pre_view_translation);
  const auto& jitter = view[rows.temporal_aa_jitter];
  auto& state = internal::state;
  // Let go after the lock.
  ComPtr<ID3D11ShaderResourceView> kept_depth = depth;
  const std::unique_lock lock(state.mutex);
  // A second trace of the frame (the first had no result) keeps the first one's word.
  if (state.noted_frame != state.frame) {
    state.camera_joined = state.noted_frame + 1 == state.frame && previous_camera == state.camera;
    state.camera = camera;
    state.noted_frame = state.frame;
  }
  state.depth.Swap(kept_depth);
  std::memcpy(state.clip_to_previous.data(), view[rows.clip_to_previous_clip].data(), 64);
  // TemporalAAJitter is in NDC, the shader's in pixels.
  state.pixel_jitter = {jitter[0] * static_cast<float>(render_size[0]) / 2.f, -jitter[1] * static_cast<float>(render_size[1]) / 2.f};
  state.render_size = render_size;
}

// Every present.
inline void NextFrame() {
  // Let go after the lock.
  std::vector<ComPtr<ID3D11Texture2D>> cleared;
  ComPtr<ID3D11ShaderResourceView> depth;
  const std::unique_lock lock(internal::state.mutex);
  ++internal::state.frame;
  cleared.swap(internal::state.cleared);
  depth.Swap(internal::state.depth);
}

// `prepare_code`: the game's prepare shader (depth at t0, velocity at t1, the motion at u1, PrepareConstants at b0).
inline void Install(std::span<const uint8_t> prepare_code) {
  internal::state.prepare_code = prepare_code;
  reshade::register_event<reshade::addon_event::clear_render_target_view>(internal::OnClearRenderTargetView);
  twattila::dlaa_bridge::before_trace.store(internal::Write);
}

inline void Uninstall() {
  twattila::dlaa_bridge::before_trace.store(nullptr);
  reshade::unregister_event<reshade::addon_event::clear_render_target_view>(internal::OnClearRenderTargetView);
}

// The game's device is going away: the addon's objects on it with it.
inline void Release(const reshade::api::device* device) {
  auto& state = internal::state;
  std::vector<ComPtr<ID3D11Texture2D>> cleared;
  ComPtr<ID3D11ShaderResourceView> depth;
  const std::unique_lock lock(state.mutex);
  cleared.swap(state.cleared);
  depth.Swap(state.depth);
  state.noted_frame = UINT64_MAX;
  if (state.device.Get() != reinterpret_cast<ID3D11Device*>(device->get_native())) return;
  state.device.Reset();
  state.private_state.Reset();
  state.prepare.Reset();
  state.constants.Reset();
}

}  // namespace talesofarise::dlss::trace_motion
