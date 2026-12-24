/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <format>
#include <mutex>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../talesofarise_dlss/native_state.hpp"
#include "../twattila/camera_cut.hpp"
#include "../twattila/dlaa_bridge.hpp"
#include "../twattila/frame_generation.hpp"
#include "../twattila/upscaler_feed.hpp"

// The helper's upscaler (Experimental, the Upscaler row): the game's DLSS evaluation (UpscaleRequest, from game_dlss.hpp's
// hook of it) through this addon's bridge to renodx-tw-dlaa64.exe (twattila/dlaa_bridge.hpp: one a
// process, the ray tracing's too) in place of the game's NGX: NVIDIA's DLSS (with Ray Reconstruction when the rays run),
// AMD's FSR or Intel's XeSS. The game's textures into the bridge's (upscale_inputs), its result into the game's DLSS
// output (upscale_output). Any frame it can't (the helper not up, no answer, no camera for FSR / XeSS) keeps the game's
// DLSS. Every Prepare of the bridge asks the same (PrepareBridge): another set would make all of its textures again.
// Frame generation (twattila/frame_generation.hpp: the helper presents): the same inputs (the bridge's
// depth and motion) with either upscaler, the frame's camera, its HUD-less image after the tone mapper (KeepFrame).
namespace twshogun2::upscaling {

using Microsoft::WRL::ComPtr;

// camera_VS_PS's floats (44 registers).
constexpr size_t CAMERA_FLOATS = 44 * 4;

// The game's DLSS evaluation (NVSDK_NGX_D3D11_DLSS_Eval_Params after the render scale and jitter): the textures' top-left
// render size in, the display size out.
struct UpscaleRequest {
  ID3D11DeviceContext* context = nullptr;
  ID3D11Resource* color = nullptr;   // RGBA16F, linear, before the tone mapper
  ID3D11Resource* depth = nullptr;   // D24S8, 0 near
  ID3D11Resource* motion = nullptr;  // RG16F, pixels x motion_scale: to where each pixel was last frame
  ID3D11Resource* output = nullptr;
  uint32_t render_width = 0;
  uint32_t render_height = 0;
  float jitter_x = 0.f;  // render pixels, NGX's
  float jitter_y = 0.f;
  float motion_scale_x = 1.f;
  float motion_scale_y = 1.f;
  bool reset = false;
  uint32_t preset = 0;  // NVSDK_NGX_DLSS_Hint_Render_Preset
  // The main view's camera_VS_PS as uploaded (position c0, view c2-c5 and projection c6-c9 on column vectors, near and
  // far c34); false: none this frame.
  bool camera = false;
  std::array<float, CAMERA_FLOATS> constants = {};
};

// What the bridge serves, set each present: the ray tracing (installed), its guides (reflections, paths, Ray
// Reconstruction) and reflections, the upscaler (0 the game's DLSS, else dlaa_bridge::UPSCALER_* + 1), Ray
// Reconstruction (0 off, else its NGX preset + 1; with the rays only) and its Reflection Distance Hint (dlaa_bridge
// Prepare's `hit_distance_fill`), frame generation (its frames' format: frame_generation::Format, unknown while off;
// its backend).
struct BridgeUse {
  bool ray_tracing = false;
  bool guides = false;
  bool reflections = false;
  uint32_t upscaler = 0;
  uint32_t ray_reconstruction = 0;
  bool reflection_distance_hint = false;
  DXGI_FORMAT frame_format = DXGI_FORMAT_UNKNOWN;
  uint32_t frame_backend = twattila::dlaa_bridge::FG_BACKEND_DLSS;
  uint32_t debug_view = 0;  // the Upscaling Debug View: 1 the motion the upscaler gets
  bool dlss_square_root = false;  // DLSS Square Root (Experimental): the scene's square root into presets L and M
};

namespace internal {

// upscale_inputs' / upscale_output's b0.
struct ShaderSettings {
  float square_root = 0.f;
  std::array<float, 2> motion_scale = {1.f, 1.f};
  float unused = 0.f;
  std::array<uint32_t, 2> render_size = {};
  uint32_t debug_view = 0;
  uint32_t unused_view = 0;
};

// A game texture's view, made again when the texture changes.
template <typename ViewType>
struct GameView {
  ComPtr<ID3D11Resource> resource;
  ComPtr<ViewType> view;
};

struct State {
  std::mutex mutex;
  BridgeUse use;
  uint64_t frame = 0;
  uint64_t evaluated_frame = UINT64_MAX;
  uint64_t viewed_frame = UINT64_MAX;  // the last one that read the game's textures through the views below
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11ComputeShader> inputs;
  ComPtr<ID3D11ComputeShader> output;
  ComPtr<ID3D11Buffer> settings;
  GameView<ID3D11ShaderResourceView> color;
  GameView<ID3D11ShaderResourceView> depth;
  GameView<ID3D11ShaderResourceView> motion;
  GameView<ID3D11UnorderedAccessView> target;
  bool failed = false;
  bool logged = false;
  // The last camera given (Ray Reconstruction's, FSR's and XeSS's matrices; row vectors, the projection without its
  // jitter) and whether there was one.
  bool camera = false;
  std::array<float, 16> world_to_view = {};
  std::array<float, 16> view_to_clip = {};
  // Frame generation's inputs of the frame (`generation_frame`), the last frame's view-projection (registers).
  twattila::frame_generation::Inputs generation;
  uint64_t generation_frame = UINT64_MAX;
  std::array<float, 16> previous_view_projection = {};
  bool previous_kept = false;
  // The last evaluation's camera and when it was, for the camera cuts (twattila/camera_cut.hpp).
  twattila::camera_cut::Pose cut_pose;
  std::chrono::steady_clock::time_point cut_time;
  twattila::camera_cut::Tracker cut_tracker;
  uint64_t cut_frame = UINT64_MAX;
};
static State state;

// A typeless game format as its views read it.
inline DXGI_FORMAT ViewFormat(DXGI_FORMAT format) {
  switch (format) {
    case DXGI_FORMAT_R24G8_TYPELESS:        return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    case DXGI_FORMAT_R32G8X24_TYPELESS:     return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    case DXGI_FORMAT_R32_TYPELESS:          return DXGI_FORMAT_R32_FLOAT;
    case DXGI_FORMAT_R16_TYPELESS:          return DXGI_FORMAT_R16_UNORM;
    case DXGI_FORMAT_R16G16_TYPELESS:       return DXGI_FORMAT_R16G16_FLOAT;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default:                                return format;
  }
}

// Whether `use` asks for Ray Reconstruction (the helper's DLSS, its row on).
inline bool AsksRayReconstruction(const BridgeUse& use) {
  return use.upscaler == twattila::dlaa_bridge::UPSCALER_DLSS + 1 && use.ray_reconstruction != 0;
}

}  // namespace internal

// Each present: what the bridge serves this frame. FSR in DLSS's place when DLSS could not start on this GPU (the
// helper's answer, latched until the game restarts; not saved, so DLSS comes back once it can: Attila's AaSettings). A
// use without Ray Reconstruction takes the bridge's flag down: the game's DLSS reaches no evaluation to do it, and the
// set stays there while a ray-traced effect is on (addon.cpp OnPresent), so the Light Bounce and the AO filter would keep
// it (their Updates run before this one: from the next present).
inline void SetUse(BridgeUse use) {
  if (use.upscaler == twattila::dlaa_bridge::UPSCALER_DLSS + 1 && twattila::dlaa_bridge::DlssRefused()) {
    use.upscaler = twattila::dlaa_bridge::UPSCALER_FSR + 1;
    use.ray_reconstruction = 0;
  }
  if (!internal::AsksRayReconstruction(use)) {
    twattila::dlaa_bridge::DropReconstruction();
  }
  const std::unique_lock lock(internal::state.mutex);
  internal::state.use = use;
  // No evaluation in the last frame: the game's textures are let go.
  if (internal::state.viewed_frame != internal::state.frame) {
    internal::state.color = {};
    internal::state.depth = {};
    internal::state.motion = {};
    internal::state.target = {};
  }
  ++internal::state.frame;
}

// Whether Ray Reconstruction is asked for (the sun draws then write the G-buffer guides).
inline bool Reconstructing() {
  const std::unique_lock lock(internal::state.mutex);
  return internal::AsksRayReconstruction(internal::state.use);
}

// Whether the helper upscaled the last frame (its colour then the bridge's: the ray tracing's last frame's light).
inline bool Upscaled() {
  const std::unique_lock lock(internal::state.mutex);
  return internal::state.evaluated_frame + 1 >= internal::state.frame && internal::state.evaluated_frame != UINT64_MAX;
}

// The bridge at `width` x `height` (the display size) for what it serves; false: not available.
inline bool PrepareBridge(ID3D11Device* device, UINT width, UINT height) {
  BridgeUse use;
  {
    const std::unique_lock lock(internal::state.mutex);
    use = internal::state.use;
  }
  const bool reconstruct = internal::AsksRayReconstruction(use);
  return twattila::dlaa_bridge::Prepare(device, width, height, use.guides || reconstruct, use.ray_tracing, use.frame_format,
                                        use.reflections, (use.upscaler != 0) ? use.upscaler - 1 : twattila::dlaa_bridge::UPSCALER_DLSS,
                                        use.frame_backend, 0u, reconstruct && use.reflection_distance_hint);
}

// The game's DLSS evaluation through the helper (frame generation alone: its inputs, the game's DLSS
// after); `guides_written`: the ray tracing's G-buffer guides this frame (Ray Reconstruction needs them). False: the game's
// DLSS runs.
inline bool Evaluate(const UpscaleRequest& request, bool guides_written) {
  auto* native = request.context;
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  BridgeUse use;
  {
    const std::unique_lock lock(internal::state.mutex);
    use = internal::state.use;
  }
  const bool generation = twattila::frame_generation::Wanted();
  ComPtr<ID3D11Texture2D> output;
  ComPtr<ID3D11DeviceContext1> native1;
  if ((use.upscaler == 0 && !generation) || native == nullptr || request.color == nullptr || request.depth == nullptr || request.motion == nullptr
      || request.output == nullptr || FAILED(request.output->QueryInterface(IID_PPV_ARGS(output.GetAddressOf())))
      || FAILED(native->QueryInterface(IID_PPV_ARGS(native1.GetAddressOf())))) {
    return false;
  }
  D3D11_TEXTURE2D_DESC output_desc = {};
  output->GetDesc(&output_desc);
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (!PrepareBridge(device.Get(), output_desc.Width, output_desc.Height)) return false;
  auto& bridge = twattila::dlaa_bridge::bridge;
  const bool nvidia_model = use.upscaler == twattila::dlaa_bridge::UPSCALER_DLSS + 1;
  const std::unique_lock lock(internal::state.mutex);
  auto& state = internal::state;
  if (state.device != device) {
    state.device = device;
    state.private_state.Reset();
    state.inputs.Reset();
    state.output.Reset();
    state.settings.Reset();
    state.color = {};
    state.depth = {};
    state.motion = {};
    state.target = {};
    ComPtr<ID3D11Device1> device1;
    const auto feature_level = device->GetFeatureLevel();
    const UINT state_flags = ((device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0)
                                 ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED
                                 : 0;
    const D3D11_BUFFER_DESC settings_desc = {.ByteWidth = sizeof(internal::ShaderSettings), .Usage = D3D11_USAGE_DEFAULT,
                                             .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    state.failed = FAILED(device->QueryInterface(IID_PPV_ARGS(device1.GetAddressOf())))
                   || FAILED(device1->CreateDeviceContextState(state_flags, &feature_level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1),
                                                               nullptr, state.private_state.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__upscale_inputs.data(), __upscale_inputs.size(), nullptr, state.inputs.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__upscale_output.data(), __upscale_output.size(), nullptr, state.output.GetAddressOf()))
                   || FAILED(device->CreateBuffer(&settings_desc, nullptr, state.settings.GetAddressOf()));
  }
  if (state.failed) return false;
  // The game's textures' views, again when they change.
  state.viewed_frame = state.frame;
  const auto shader_view = [&](ID3D11Resource* resource, internal::GameView<ID3D11ShaderResourceView>* cached) {
    if (cached->resource.Get() == resource) return cached->view.Get();
    cached->resource = resource;
    cached->view.Reset();
    ComPtr<ID3D11Texture2D> texture;
    D3D11_TEXTURE2D_DESC desc = {};
    if (SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf())))) texture->GetDesc(&desc);
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = internal::ViewFormat(desc.Format), .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                       .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
    if (!texture || FAILED(device->CreateShaderResourceView(resource, &view_desc, cached->view.GetAddressOf()))) cached->view.Reset();
    return cached->view.Get();
  };
  auto* color = shader_view(request.color, &state.color);
  auto* depth = shader_view(request.depth, &state.depth);
  auto* motion = shader_view(request.motion, &state.motion);
  if (state.target.resource.Get() != request.output) {
    state.target.resource = request.output;
    state.target.view.Reset();
    const D3D11_UNORDERED_ACCESS_VIEW_DESC target_desc = {.Format = internal::ViewFormat(output_desc.Format), .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
    if (FAILED(device->CreateUnorderedAccessView(request.output, &target_desc, state.target.view.GetAddressOf()))) state.target.view.Reset();
  }
  if (!state.logged) {
    state.logged = true;
    renodx::utils::log::i(std::format("[Shogun 2] Helper upscaler {}: {}x{} -> {}x{}, motion scale {} {}, output format {}, views {} {} {} {}",
                                      use.upscaler - 1, request.render_width, request.render_height, output_desc.Width, output_desc.Height,
                                      request.motion_scale_x, request.motion_scale_y, static_cast<int>(output_desc.Format), color != nullptr,
                                      depth != nullptr, motion != nullptr, static_cast<bool>(state.target.view)));
  }
  if (color == nullptr || depth == nullptr || motion == nullptr || !state.target.view || request.render_width == 0
      || request.render_width > bridge.width || request.render_height > bridge.height) {
    return false;
  }
  // The camera's registers (column vectors): view c2-c5, projection c6-c9 without its jitter (its z column's x and y),
  // position c0, near and far c34.
  constexpr size_t VIEW = 2 * 4;
  constexpr size_t PROJECTION = 6 * 4;
  constexpr size_t NEAR_FAR = 34 * 4;
  std::array<float, 16> view = {};
  std::array<float, 16> projection = {};
  std::copy_n(request.constants.begin() + VIEW, 16, view.begin());
  std::copy_n(request.constants.begin() + PROJECTION, 16, projection.begin());
  projection[2] = 0.f;
  projection[6] = 0.f;
  // Ray Reconstruction's, FSR's and XeSS's matrices (row vectors: the registers' transposes); the last camera kept for a
  // frame without one.
  if (request.camera) {
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) {
        state.world_to_view[(column * 4) + row] = view[(row * 4) + column];
        state.view_to_clip[(column * 4) + row] = projection[(row * 4) + column];
      }
    }
    state.camera = true;
  }
  // A camera cut: the histories start again on its first frame [NV: DLSS Programming Guide 310.9.16 3.13], told from the two cameras
  // as Attila's (twattila/camera_cut.hpp); the game's own reset flag stays beside it.
  bool reset = request.reset;
  if (request.camera && state.cut_frame != state.frame) {
    twattila::camera_cut::Pose pose = {.position = {request.constants[0], request.constants[1], request.constants[2]}};
    for (size_t axis = 0; axis < 3; ++axis) std::copy_n(view.begin() + (axis * 4), 3, pose.axes[axis].begin());
    const auto now = std::chrono::steady_clock::now();
    if (state.cut_frame + 1 == state.frame) {
      const float seconds = std::max(std::chrono::duration<float>(now - state.cut_time).count(), 1e-6f);
      const bool cut = twattila::camera_cut::Test(state.cut_pose, pose, seconds, twattila::camera_cut::move_limit.load(std::memory_order_relaxed),
                                                  &state.cut_tracker)
                           .cut;
      // The rays' histories too, with the next trace (twattila/rt_core.hpp's RT_DI_RESET).
      if (cut) {
        twattila::camera_cut::untold_cut.store(true, std::memory_order_relaxed);
      }
      reset = reset || cut;
    } else {
      state.cut_tracker = {};
    }
    state.cut_pose = pose;
    state.cut_time = now;
    state.cut_frame = state.frame;
  }
  if (use.upscaler != 0 && !nvidia_model && !state.camera) return false;
  const bool reconstruct = internal::AsksRayReconstruction(use) && guides_written && bridge.guides && state.camera;
  // Before the tone mapper every upscaler takes the light as it is [NV: DLSS Programming Guide 310.9.16 3.1.2]. DLSS Square
  // Root, off [OURS: to compare, as in Divinity: Original Sin]: the shared rule's root for L and M, never under Ray
  // Reconstruction.
  const float render_scale = static_cast<float>(request.render_width) / static_cast<float>(output_desc.Width);
  const auto color_stage = ((use.dlss_square_root && !reconstruct) ? twattila::upscaler_feed::ColorStage::TONE_MAPPED
                                                                   : twattila::upscaler_feed::ColorStage::SCENE_LINEAR);
  const bool square_root = twattila::upscaler_feed::SquareRootFeed(color_stage, twattila::upscaler_feed::NamedPreset(request.preset, render_scale),
                                                                   reconstruct, nvidia_model, true);
  bridge.color_square_root = square_root;
  const internal::ShaderSettings settings = {
      .square_root = square_root ? 1.f : 0.f,
      .motion_scale = {request.motion_scale_x, request.motion_scale_y},
      .render_size = {request.render_width, request.render_height},
      .debug_view = use.debug_view,
  };
  twattila::dlaa_bridge::BeforeSharedWrites(native);
  bool evaluated = false;
  {
    const talesofarise::dlss::ContextStateScope scope(native1.Get(), state.private_state.Get());
    native->UpdateSubresource(state.settings.Get(), 0, nullptr, &settings, 0, 0);
    const std::array<ID3D11ShaderResourceView*, 3> sources = {color, depth, motion};
    const std::array<ID3D11UnorderedAccessView*, 3> destinations = {bridge.color.uav.Get(), bridge.depth.uav.Get(), bridge.motion.uav.Get()};
    native->CSSetShader(state.inputs.Get(), nullptr, 0);
    native->CSSetShaderResources(0, static_cast<UINT>(sources.size()), sources.data());
    native->CSSetUnorderedAccessViews(0, static_cast<UINT>(destinations.size()), destinations.data(), nullptr);
    native->CSSetConstantBuffers(0, 1, state.settings.GetAddressOf());
    native->Dispatch((request.render_width + 7) / 8, (request.render_height + 7) / 8, 1);
    native->ClearState();
    twattila::dlaa_bridge::RayReconstruction reconstruction = {.preset = (use.ray_reconstruction != 0) ? use.ray_reconstruction - 1 : 0u,
                                                               .world_to_view = state.world_to_view,
                                                               .view_to_clip = state.view_to_clip};
    evaluated = use.upscaler != 0
                && twattila::dlaa_bridge::Evaluate(native, request.render_width, request.render_height, request.jitter_x, request.jitter_y,
                                                   reset || state.evaluated_frame + 1 != state.frame, request.preset, reconstruct ? &reconstruction : nullptr,
                                                   nvidia_model ? nullptr : &state.view_to_clip);
    if (evaluated) {
      // The Debug View's motion and the dimmed scene: the upscaler's inputs.
      const std::array<ID3D11ShaderResourceView*, 3> results = {bridge.output.srv.Get(), bridge.motion.srv.Get(), bridge.color.srv.Get()};
      ID3D11UnorderedAccessView* target = state.target.view.Get();
      native->CSSetShader(state.output.Get(), nullptr, 0);
      native->CSSetShaderResources(0, static_cast<UINT>(results.size()), results.data());
      native->CSSetUnorderedAccessViews(0, 1, &target, nullptr);
      native->CSSetConstantBuffers(0, 1, state.settings.GetAddressOf());
      native->Dispatch((output_desc.Width + 7) / 8, (output_desc.Height + 7) / 8, 1);
    }
  }
  if (evaluated) state.evaluated_frame = state.frame;
  // Frame generation's camera: no jitter (its view-projection made again from the view and the projection without it).
  if (generation && request.camera) {
    std::array<float, 16> view_projection = {};
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) {
        for (size_t k = 0; k < 4; ++k) view_projection[(row * 4) + column] += projection[(row * 4) + k] * view[(k * 4) + column];
      }
    }
    state.generation = {
        .width = request.render_width,
        .height = request.render_height,
        .jitter_x = request.jitter_x,
        .jitter_y = request.jitter_y,
        .reset = reset,
        .near_plane = request.constants[NEAR_FAR],
        .far_plane = request.constants[NEAR_FAR + 1],
    };
    twattila::frame_generation::SetCamera(&state.generation, projection, view, view_projection,
                                           ((reset || !state.previous_kept) ? view_projection : state.previous_view_projection),
                                           {request.constants[0], request.constants[1], request.constants[2]});
    state.previous_view_projection = view_projection;
    state.previous_kept = true;
    state.generation_frame = state.frame;
  }
  return evaluated;
}

// After the tone mapper (tonemap00 / 01, the display size, before the UI; after the Debug View): frame generation's
// HUD-less image from its target and the frame's inputs.
inline void KeepFrame(reshade::api::command_list* cmd_list) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.generation_frame != internal::state.frame) return;
  internal::state.generation_frame = UINT64_MAX;
  ComPtr<ID3D11RenderTargetView> target_view;
  native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  if (!target_view) return;
  ComPtr<ID3D11Resource> resource;
  target_view->GetResource(resource.GetAddressOf());
  if (ComPtr<ID3D11Texture2D> target; SUCCEEDED(resource.As(&target))) {
    twattila::frame_generation::KeepFrame(native, target.Get(), internal::state.generation);
  }
}

// The game's device is going away: the addon's objects on it with it, and the bridge's (after the ray tracing's).
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (const std::unique_lock lock(internal::state.mutex); internal::state.device.Get() == native) {
    auto& state = internal::state;
    state.device.Reset();
    state.private_state.Reset();
    state.inputs.Reset();
    state.output.Reset();
    state.settings.Reset();
    state.color = {};
    state.depth = {};
    state.motion = {};
    state.target = {};
    state.failed = false;
  }
  twattila::dlaa_bridge::OnDestroyDevice(native);
}

}  // namespace twshogun2::upscaling
