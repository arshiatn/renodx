/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./anti_aliasing.hpp"
#include "./camera_cut.hpp"
#include "./depth_levels.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_history.hpp"
#include "./light_bounce.hpp"
#include "./pass_timing.hpp"

// The visibility bitmask ambient occlusion in place of a game's AO pixel shader draw (Attila's, Thrones of Britannia's
// and Rome II's ssao.hlsl ps_pixel_resolve, bitmask_ssao.hlsli; Troy's and Pharaoh's ssao2.hlsl HBAO,
// twwarhammer2/bitmask_ao.hlsli): the replacement is the game's code only (Ambient Occlusion Game's costs what it did),
// so the addon's own shader (compiled from the same file with AO_BITMASK) is drawn instead, with the game's bindings and
// the addon's settings at b13:
// - Depth Levels (depth_levels.hpp): before it, of the game's depth (its t0), bound at depth_levels::SLOT.
// - Below full resolution, with Temporal Smoothing or the Denoiser, it draws into the addon's target (the result and its
//   distance from the camera; below full resolution 1 / scale of the size, each pixel the one at its texel x scale) with
//   the game's
//   draw and a viewport of that size, then the pass's other builds the same way, each reading the one before at t40:
//   the resolve (Temporal Smoothing, at the frame's first draw: into one of two histories, reading the other at t42 and
//   the camera of the last frame at b10, a copy of its b0 made after the draw), the denoiser (into the denoised
//   target), and the game's draw at its size with the upsample (ao_upsample.hlsli at Half resolution) into the game's
//   target; the game's blur after it as before.
// - Sky Light Through Openings (bitmask_ssao.hlsli AO_SKY, d_gtvb_unified_build_1204.md sec. 3.14): the frame's
//   first standard sun draw of the main view copies its lighting_VS_PS (the game's ambient cube); the next AO draws
//   with a copy from this frame or the last are the sky build, the copy at b12.
// The game's bindings are put back after it. D3D11, no MSAA.
namespace twattila::ao_pass {

using Microsoft::WRL::ComPtr;

// A game's AO pass (its pixel shader's hash) and the addon's Visibility Bitmask shader drawn in its place.
struct AmbientOcclusionDraw {
  uint32_t shader_hash = 0u;
  std::span<const uint8_t> bitmask;
  std::span<const uint8_t> sky;       // Sky Light Through Openings (none: not offered)
  std::span<const uint8_t> upsample;  // into the game's target from the addon's (none: no Half resolution)
  std::span<const uint8_t> resolve;   // Temporal Smoothing (none: not offered)
  std::span<const uint8_t> denoise;   // the Denoiser (none: not offered)
  // The game's blurs of the pass's result, in order (Attila's blur_x, blur_y), where the pass writes white under the rays'
  // ambient (rt_ambient_alone) and only the lights and the reflections read the last one's target (a reader census of
  // the traces): under Path-Traced Ambient they are left out, that target cleared white (rt_scene.hpp OnAmbientBlurDraw).
  // 0: none, the game's draws as they are.
  std::array<uint32_t, 2> blurs = {};
};

namespace internal {

constexpr UINT SETTINGS_SLOT = 13;
constexpr UINT DEPTH_SLOT = 0;
constexpr UINT INPUT_SLOT = 40;
constexpr UINT HISTORY_SLOT = 42;
constexpr UINT PREVIOUS_CAMERA_SLOT = 10;
constexpr UINT CAMERA_SLOT = 0;
constexpr UINT SKY_SLOT = 12;

// The addon's shader made from a pass's bytecode.
struct OwnShader {
  const uint8_t* bytecode = nullptr;
  ComPtr<ID3D11PixelShader> shader;
};

// Made on the game's device, again when it changes (the targets again when the ambient occlusion's size does; each
// when first needed). R16G16: the result and its distance; the histories R16G16B16A16 with their frame counts.
struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  std::vector<OwnShader> shaders;
  ComPtr<ID3D11Buffer> settings;
  UINT width = 0;  // the targets'
  UINT height = 0;
  frame_history::Target raw;
  std::array<frame_history::Target, 2> history;
  frame_history::Target denoised;
  size_t history_index = 0;  // the one the last resolve wrote
  ComPtr<ID3D11Buffer> previous_camera;
  ComPtr<ID3D11Buffer> sky_lighting;  // a sun draw's lighting_VS_PS (Sky Light Through Openings)
  std::vector<std::string> failures;  // what could not be made, each logged once
};

struct Runtime {
  std::shared_mutex mutex;
  // Set by the addon every present.
  bool bitmask = false;
  bool temporal = false;
  float scale = 1.f;  // the game's size over the ambient occlusion's
  bool denoise = false;
  // The shader draws into the addon's target (bitmask_ssao.hlsli: below full resolution, or with the Temporal Smoothing
  // or Denoiser rows on, also while Ray Reconstruction leaves their passes out).
  bool own_targets = false;
  bool sky = false;
  uint64_t frame = 0;
  uint64_t sky_frame = 0;  // objects.sky_lighting's
  uint64_t drawn_frame = UINT64_MAX;
  uint64_t resolved_frame = UINT64_MAX;  // the last resolve's (Temporal Smoothing)
  std::array<UINT, 2> resolved_size = {};  // the 3D image's in the game's target then (below it under DLSS)
  // The addon's shader settings (Install).
  const void* settings = nullptr;
  UINT settings_size = 0;
  std::vector<uint8_t> padded_settings;  // what the constant buffer gets: they and zeros up to its size
  DeviceObjects objects;
  // The game's bindings during its draw, put back after it.
  ComPtr<ID3D11PixelShader> game_shader;
  ComPtr<ID3D11Buffer> game_settings;
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
  ComPtr<ID3D11DepthStencilView> game_depth;
  ComPtr<ID3D11BlendState> game_blend;
  std::array<FLOAT, 4> game_blend_factor = {};
  UINT game_sample_mask = 0;
  ComPtr<ID3D11ShaderResourceView> game_input_view;
  ComPtr<ID3D11ShaderResourceView> game_history_view;
  ComPtr<ID3D11ShaderResourceView> game_levels_view;
  ComPtr<ID3D11Buffer> game_constants;
  bool sky_drawn = false;
  ComPtr<ID3D11Buffer> game_sky;
};

static Runtime runtime;

inline ID3D11DeviceContext* NativeContext(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return nullptr;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return nullptr;
  return native;
}

}  // namespace internal

constexpr auto OnAmbientOcclusionDraw = []<typename T, typename Context>(
                                            Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    auto* native = internal::NativeContext(command.cmd_list);
    if (native == nullptr) return {};
    auto& runtime = internal::runtime;
    const std::unique_lock lock(runtime.mutex);
    if (!runtime.bitmask || runtime.settings == nullptr) return {};

    std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_target_pointers = {};
    ComPtr<ID3D11DepthStencilView> game_depth;
    native->OMGetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(),
                               game_depth.GetAddressOf());
    for (size_t index = 0; index < game_targets.size(); ++index) game_targets[index].Attach(game_target_pointers[index]);
    // Its one target (the ambient occlusion), single-sampled.
    if (!game_targets[0] || game_targets[1]) return {};
    ComPtr<ID3D11Resource> target_resource;
    game_targets[0]->GetResource(target_resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> target_texture;
    if (FAILED(target_resource.As(&target_texture))) return {};
    D3D11_TEXTURE2D_DESC target_desc = {};
    target_texture->GetDesc(&target_desc);
    if (target_desc.SampleDesc.Count != 1) return {};
    ComPtr<ID3D11BlendState> game_blend;
    std::array<FLOAT, 4> game_blend_factor = {};
    UINT game_sample_mask = 0;
    native->OMGetBlendState(game_blend.GetAddressOf(), game_blend_factor.data(), &game_sample_mask);

    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    auto& objects = runtime.objects;
    if (objects.device != device) {
      objects = {};
      objects.device = device;
    }
    // The addon's shaders for this pass and its settings buffer (made once on the device; without them the game's AO).
    const auto& draw = command.template GetCallbackData<T>();
    // `what` could not be made: said once a device; every draw tries again.
    const auto note_failure = [&](std::string what) {
      if (std::ranges::find(objects.failures, what) != objects.failures.end()) return;
      renodx::utils::log::w(std::format("[Total War] Ambient Occlusion: could not make {}: the game's ambient occlusion until it can.", what));
      objects.failures.push_back(std::move(what));
    };
    const auto own_shader = [&](const char* name, std::span<const uint8_t> bytecode) -> ComPtr<ID3D11PixelShader> {
      const auto own = std::ranges::find(objects.shaders, bytecode.data(), &internal::OwnShader::bytecode);
      if (own != objects.shaders.end()) return own->shader;
      ComPtr<ID3D11PixelShader> shader;
      if (const HRESULT result = device->CreatePixelShader(bytecode.data(), bytecode.size(), nullptr, shader.GetAddressOf()); FAILED(result)) {
        note_failure(std::format("its shader {} (0x{:08X})", name, static_cast<uint32_t>(result)));
        return nullptr;
      }
      objects.shaders.push_back({.bytecode = bytecode.data(), .shader = shader});
      return shader;
    };
    // Sky Light Through Openings with a copy of the ambient cube from this frame's sun draws or the last's (the AO
    // draws before them); else today's build. At any view's AO draw, not only the main view's (sec. 3.14.4): the cube is
    // in world space and each view brings its own `view`.
    const bool sky =
        runtime.sky && !draw.sky.empty() && objects.sky_lighting && runtime.frame - runtime.sky_frame <= 1u;
    const char* const bitmask_name = sky ? "ao_bitmask_sky" : "ao_bitmask";
    const ComPtr<ID3D11PixelShader> bitmask = own_shader(bitmask_name, sky ? draw.sky : draw.bitmask);
    const bool own_targets = runtime.own_targets;
    const ComPtr<ID3D11PixelShader> upsample = (own_targets ? own_shader("ao_upsample", draw.upsample) : nullptr);
    const ComPtr<ID3D11PixelShader> resolve = (runtime.temporal ? own_shader("ao_resolve", draw.resolve) : nullptr);
    const ComPtr<ID3D11PixelShader> denoise = (runtime.denoise ? own_shader("ao_denoise", draw.denoise) : nullptr);
    const UINT settings_bytes = (runtime.settings_size + 15u) & ~15u;
    if (!objects.settings) {
      const D3D11_BUFFER_DESC settings_desc = {
          .ByteWidth = settings_bytes,
          .Usage = D3D11_USAGE_DEFAULT,
          .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
      };
      if (const HRESULT result = device->CreateBuffer(&settings_desc, nullptr, objects.settings.GetAddressOf()); FAILED(result)) {
        note_failure(std::format("its settings buffer of {} bytes (0x{:08X})", settings_bytes, static_cast<uint32_t>(result)));
      }
    }
    // The shaders read these from the settings: without their shaders or targets the game's AO.
    if (!bitmask || !objects.settings || (own_targets && !upsample) || (runtime.temporal && !resolve)
        || (runtime.denoise && !denoise)) {
      return {};
    }
    const auto ao_width = static_cast<UINT>(std::ceil(target_desc.Width / runtime.scale));
    const auto ao_height = static_cast<UINT>(std::ceil(target_desc.Height / runtime.scale));
    if (own_targets) {
      if (objects.width != ao_width || objects.height != ao_height) {
        objects.raw = {};
        objects.history = {};
        objects.denoised = {};
        objects.width = ao_width;
        objects.height = ao_height;
      }
      const auto make = [&](frame_history::Target* target, DXGI_FORMAT format = DXGI_FORMAT_R16G16_FLOAT) {
        return target->rtv || frame_history::MakeTarget(device.Get(), ao_width, ao_height, format, target);
      };
      bool made = make(&objects.raw) && (!runtime.denoise || make(&objects.denoised));
      if (made && runtime.temporal && !objects.history[1].rtv) {
        made = make(&objects.history[0], DXGI_FORMAT_R16G16B16A16_FLOAT)
               && make(&objects.history[1], DXGI_FORMAT_R16G16B16A16_FLOAT);
        // No history yet (distance 0: nothing there).
        constexpr float NOTHING[4] = {0.f, 0.f, 0.f, 0.f};
        for (const frame_history::Target& history : objects.history) {
          if (history.rtv) native->ClearRenderTargetView(history.rtv.Get(), NOTHING);
        }
      }
      if (!made) {
        note_failure(std::format("its targets at {} x {}", ao_width, ao_height));
        objects.width = 0;
        return {};
      }
    }

    // Pass dump (test only): the game's draw with the inputs, the outputs before and, at the post callback, after (the
    // game's target too: a draw-hosted pass) and the CPU state the replay sets.
    pass_dump::Begin(native, "ao.draw");
    if (pass_dump::Recording()) {
      pass_dump::Value("ao.frame", runtime.frame);
      pass_dump::Value("ao.drawn_frame", runtime.drawn_frame);
      pass_dump::Value("ao.resolved_frame", runtime.resolved_frame);
      pass_dump::Value("ao.resolved_width", runtime.resolved_size[0]);
      pass_dump::Value("ao.resolved_height", runtime.resolved_size[1]);
      pass_dump::Value("frame_history.render_width", frame_history::render_width.load());
      pass_dump::Value("frame_history.render_height", frame_history::render_height.load());
      pass_dump::Value("ao.temporal", runtime.temporal);
      pass_dump::Value("ao.denoise", runtime.denoise);
      pass_dump::Value("ao.scale", runtime.scale);
      pass_dump::Value("ao.sky", sky);
      pass_dump::Resource(native, "ao.sky_lighting", objects.sky_lighting.Get());
      pass_dump::Value("ao.history_index", objects.history_index);
      pass_dump::Value("frame_history.effect_share", frame_history::effect_share.load());
      pass_dump::Resource(native, "ao.target", target_resource.Get());
      {
        const std::unique_lock levels_lock(depth_levels::internal::runtime.mutex);
        pass_dump::Resource(native, "ao.levels", depth_levels::internal::runtime.objects.texture.Get());
      }
      pass_dump::Resource(native, "ao.raw", objects.raw.srv.Get());
      pass_dump::Resource(native, "ao.history_0", objects.history[0].srv.Get());
      pass_dump::Resource(native, "ao.history_1", objects.history[1].srv.Get());
      pass_dump::Resource(native, "ao.denoised", objects.denoised.srv.Get());
      pass_dump::Resource(native, "ao.previous_camera", objects.previous_camera.Get());
    }
    // No-op in the game, where it is always true; in the replay the game's own draw, nothing of ours set yet.
    if (!pass_dump::Bytes("ao.settings", runtime.settings, runtime.settings_size)) return {};
    native->PSGetShader(runtime.game_shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
    native->PSGetConstantBuffers(internal::SETTINGS_SLOT, 1, runtime.game_settings.ReleaseAndGetAddressOf());
    runtime.padded_settings.assign(settings_bytes, 0u);
    std::memcpy(runtime.padded_settings.data(), runtime.settings, runtime.settings_size);
    native->UpdateSubresource(objects.settings.Get(), 0, nullptr, runtime.padded_settings.data(), 0, 0);
    native->PSSetShader(bitmask.Get(), nullptr, 0);
    native->PSSetConstantBuffers(internal::SETTINGS_SLOT, 1, objects.settings.GetAddressOf());
    runtime.sky_drawn = sky;
    if (sky) {
      native->PSGetConstantBuffers(internal::SKY_SLOT, 1, runtime.game_sky.ReleaseAndGetAddressOf());
      native->PSSetConstantBuffers(internal::SKY_SLOT, 1, objects.sky_lighting.GetAddressOf());
    }

    runtime.game_targets = game_targets;
    runtime.game_depth = game_depth;
    runtime.game_blend = game_blend;
    runtime.game_blend_factor = game_blend_factor;
    runtime.game_sample_mask = game_sample_mask;
    native->PSGetShaderResources(internal::INPUT_SLOT, 1, runtime.game_input_view.ReleaseAndGetAddressOf());
    native->PSGetShaderResources(internal::HISTORY_SLOT, 1, runtime.game_history_view.ReleaseAndGetAddressOf());
    native->PSGetShaderResources(depth_levels::SLOT, 1, runtime.game_levels_view.ReleaseAndGetAddressOf());
    native->PSGetConstantBuffers(internal::PREVIOUS_CAMERA_SLOT, 1, runtime.game_constants.ReleaseAndGetAddressOf());

    ComPtr<ID3D11ShaderResourceView> depth_view;
    native->PSGetShaderResources(internal::DEPTH_SLOT, 1, depth_view.GetAddressOf());
    if (depth_view) {
      // depth_levels.hpp's dispatches, marked here (Build puts the compute bindings back: no uses.tsv rows).
      const pass_timing::OwnPass mark(native, "depth_levels", pass_timing::Stage::NONE);
      const ComPtr<ID3D11ShaderResourceView> levels = depth_levels::Build(native, depth_view.Get());
      native->PSSetShaderResources(depth_levels::SLOT, 1, levels.GetAddressOf());
    }

    if (own_targets) {
      // The addon's passes at the ambient occlusion's size (no depth / stencil, no blending), each target set before its
      // input (no texture bound as both); then the game's draw with the upsample reading the last at t40, with the game's
      // viewports, targets and blending.
      std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_viewports = {};
      UINT game_viewport_count = static_cast<UINT>(game_viewports.size());
      native->RSGetViewports(&game_viewport_count, game_viewports.data());
      D3D11_VIEWPORT viewport = game_viewports[0];
      viewport = {
          .TopLeftX = std::floor(viewport.TopLeftX / runtime.scale),
          .TopLeftY = std::floor(viewport.TopLeftY / runtime.scale),
          .Width = std::ceil(viewport.Width / runtime.scale),
          .Height = std::ceil(viewport.Height / runtime.scale),
          .MinDepth = viewport.MinDepth,
          .MaxDepth = viewport.MaxDepth,
      };
      native->RSSetViewports(1, &viewport);
      native->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
      // Each pass a Time Each Pass line (`name`: its shader's).
      const auto pass = [&](const char* name, const frame_history::Target& target, ID3D11PixelShader* shader,
                            ID3D11ShaderResourceView* input) {
        const pass_timing::OwnPass mark(native, name, pass_timing::Stage::PIXEL);
        ID3D11RenderTargetView* targets[] = {target.rtv.Get()};
        native->OMSetRenderTargets(1, targets, nullptr);
        native->PSSetShaderResources(internal::INPUT_SLOT, 1, &input);
        native->PSSetShader(shader, nullptr, 0);
        frame_history::DrawAgain(native, command.arguments);
      };
      pass(bitmask_name, objects.raw, bitmask.Get(), nullptr);
      ID3D11ShaderResourceView* current = objects.raw.srv.Get();
      if (runtime.temporal && runtime.drawn_frame != runtime.frame) {
        const size_t previous_index = objects.history_index;
        objects.history_index ^= 1;
        // No history (distance 0: nothing there), as at the start: at a camera cut (this draw may be the frame's first
        // sight of the main view's camera, before the sun light draws: anti_aliasing::NoteMainCamera), where the last
        // resolve was not the frame before (Ray Reconstruction, which leaves this pass out, just stopped), and where the 3D
        // image had another size then (a point lies elsewhere in the same textures).
        ComPtr<ID3D11Buffer> camera;
        native->PSGetConstantBuffers(internal::CAMERA_SLOT, 1, camera.GetAddressOf());
        anti_aliasing::NoteMainCamera(camera.Get());
        const auto render_size = frame_history::RenderSize(target_desc.Width, target_desc.Height);
        if (camera_cut::frame_cut.load(std::memory_order_relaxed) || runtime.resolved_frame + 1 != runtime.frame
            || runtime.resolved_size != render_size) {
          constexpr float NOTHING[4] = {0.f, 0.f, 0.f, 0.f};
          native->ClearRenderTargetView(objects.history[previous_index].rtv.Get(), NOTHING);
        }
        runtime.resolved_frame = runtime.frame;
        runtime.resolved_size = render_size;
        ID3D11ShaderResourceView* history[] = {objects.history[previous_index].srv.Get()};
        native->PSSetShaderResources(internal::HISTORY_SLOT, 1, history);
        ID3D11Buffer* previous_camera[] = {objects.previous_camera.Get()};
        native->PSSetConstantBuffers(internal::PREVIOUS_CAMERA_SLOT, 1, previous_camera);
        pass("ao_resolve", objects.history[objects.history_index], resolve.Get(), current);
        current = objects.history[objects.history_index].srv.Get();
      }
      if (runtime.denoise) {
        pass("ao_denoise", objects.denoised, denoise.Get(), current);
        current = objects.denoised.srv.Get();
      }

      native->RSSetViewports(game_viewport_count, game_viewports.data());
      native->OMSetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(),
                                 game_depth.Get());
      native->OMSetBlendState(game_blend.Get(), game_blend_factor.data(), game_sample_mask);
      native->PSSetShaderResources(internal::INPUT_SLOT, 1, &current);
      native->PSSetShader(upsample.Get(), nullptr, 0);
    }
    runtime.drawn_frame = runtime.frame;

    // After the draw: this frame's camera for the next (Temporal Smoothing), and the game's bindings back.
    return {
        .post_callback = [](Context& post, const void*) {
          auto* post_native = internal::NativeContext(post.cmd_list);
          if (post_native == nullptr) return;
          pass_dump::End(post_native);
          auto& post_runtime = internal::runtime;
          const std::unique_lock post_lock(post_runtime.mutex);
          auto& post_objects = post_runtime.objects;
          if (post_runtime.temporal && post_objects.device) {
            ComPtr<ID3D11Buffer> camera;
            post_native->PSGetConstantBuffers(internal::CAMERA_SLOT, 1, camera.GetAddressOf());
            if (camera) {
              frame_history::KeepCamera(post_objects.device.Get(), post_native, camera.Get(),
                                        std::addressof(post_objects.previous_camera));
            }
          }
          std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> restored = {};
          for (size_t index = 0; index < restored.size(); ++index) {
            restored[index] = post_runtime.game_targets[index].Get();
          }
          post_native->OMSetRenderTargets(static_cast<UINT>(restored.size()), restored.data(),
                                          post_runtime.game_depth.Get());
          post_native->OMSetBlendState(post_runtime.game_blend.Get(), post_runtime.game_blend_factor.data(),
                                       post_runtime.game_sample_mask);
          post_native->PSSetShader(post_runtime.game_shader.Get(), nullptr, 0);
          post_native->PSSetConstantBuffers(internal::SETTINGS_SLOT, 1, post_runtime.game_settings.GetAddressOf());
          post_native->PSSetShaderResources(internal::INPUT_SLOT, 1, post_runtime.game_input_view.GetAddressOf());
          post_native->PSSetShaderResources(internal::HISTORY_SLOT, 1, post_runtime.game_history_view.GetAddressOf());
          post_native->PSSetShaderResources(depth_levels::SLOT, 1, post_runtime.game_levels_view.GetAddressOf());
          post_native->PSSetConstantBuffers(internal::PREVIOUS_CAMERA_SLOT, 1,
                                            post_runtime.game_constants.GetAddressOf());
          if (post_runtime.sky_drawn) {
            post_native->PSSetConstantBuffers(internal::SKY_SLOT, 1, post_runtime.game_sky.GetAddressOf());
            post_runtime.game_sky.Reset();
          }
          post_runtime.game_targets = {};
          post_runtime.game_depth.Reset();
          post_runtime.game_blend.Reset();
          post_runtime.game_shader.Reset();
          post_runtime.game_settings.Reset();
          post_runtime.game_input_view.Reset();
          post_runtime.game_history_view.Reset();
          post_runtime.game_levels_view.Reset();
          post_runtime.game_constants.Reset();
        },
    };
  }
};

// A standard sun draw (light_bounce::SunDraw): with Sky Light Through Openings, the frame's first of the main view
// copies its lighting_VS_PS (the ambient cube at c2-c7) for the next frame's AO draws (sec. 3.14.4, D5: the AO draws
// before the sun draws; the cube changes slowly). Registered for as long as the add-on is installed, not only while the
// row is on (sec. 3.14.4's wording): off, a lock and a bool a draw.
constexpr auto OnSunDraw = []<typename T, typename Context>(
                               Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    auto& runtime = internal::runtime;
    const std::unique_lock lock(runtime.mutex);
    if (!runtime.sky || runtime.sky_frame == runtime.frame) return {};
    auto* native = internal::NativeContext(command.cmd_list);
    if (native == nullptr || !frame_history::MainViewport(native)) return {};
    const auto& sun_draw = command.template GetCallbackData<T>();
    // On the AO's device (its objects are made at its draw).
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    ComPtr<ID3D11Buffer> lighting;
    native->PSGetConstantBuffers(sun_draw.lighting_slot, 1, lighting.GetAddressOf());
    if (device != runtime.objects.device || !lighting) return {};
    frame_history::KeepCamera(device.Get(), native, lighting.Get(), std::addressof(runtime.objects.sky_lighting));
    runtime.sky_frame = runtime.frame;
    return {};
  }
};

// The Resolution setting's item (Full, 3/4, Half, 1/4) as the game's size over the ambient occlusion's; with Effects at
// Output Resolution x the render share (at least full), the detail of 100%.
inline float ResolutionScale(float resolution) {
  constexpr std::array<float, 4> SCALES = {1.f, 4.f / 3.f, 2.f, 4.f};
  return std::max(SCALES[std::clamp(static_cast<int>(resolution), 0, 3)]
                      * frame_history::effect_share.load(std::memory_order_relaxed),
                  1.f);
}

// Every present: the visibility bitmask ambient occlusion on or off, its Temporal Smoothing, its resolution (`scale`: the
// game's size over its own, 1 full), Denoiser (the shaders read them from the settings too) and Sky Light Through
// Openings; returns the noise's frame for the shader (0-63; 0 without Temporal Smoothing: the noise stands still).
// Under Ray Reconstruction no history and no denoiser of ours, and white noise in our pass, new in every pixel and frame
// whatever Temporal Smoothing says (a negative frame, bitmask_ssao.hlsli AmbientNoise; they repeat after 2^20) [NV: DLSS-RR
// Integration Guide 3.5 Sampling and Noise, printed p21: inputs with minimal correlation spatially and temporally, white
// noise or a high-quality hash, no sampling pattern shared across the screen; p22: RR "allows turning off other
// denoising passes"]. Not yet all the way to the lights: what they read still went through the game's blurs (rt_scene.hpp
// OnAmbientBlurDraw leaves those out under Path-Traced Ambient only) and, below full resolution, the upsample, which make
// neighbouring pixels alike. The new form (AO_TEST_ARM's arms, not bound here yet) leaves out the game's blurs alone;
// below full resolution it keeps a filter, a history and an upsample under Ray Reconstruction too. Our history and our
// denoiser come back once bridge.reconstructing goes false: the next evaluation without RR, or Release (anti_aliasing.hpp
// Update, when an anti-aliasing without the helper takes over).
// bridge.nrd_ambient (NRD asked for the rays' ambient occlusion) is not asked here, as ao_filter.hpp's Update does for the
// rays' too: this one is drawn only where no rays were traced, so NRD never has it.
inline float Update(bool bitmask, bool temporal, float scale, bool denoise, bool sky = false) {
  const bool reconstructing = dlaa_bridge::bridge.reconstructing;
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.bitmask = bitmask;
  internal::runtime.temporal = bitmask && temporal && !reconstructing;
  internal::runtime.scale = std::max(scale, 1.f);
  internal::runtime.denoise = bitmask && denoise && !reconstructing;
  internal::runtime.own_targets = bitmask && (internal::runtime.scale > 1.f || temporal || denoise);
  internal::runtime.sky = bitmask && sky;
  // Off: no copy kept.
  if (!internal::runtime.sky) {
    internal::runtime.objects.sky_lighting.Reset();
  }
  // Off: its memory and its depth levels' back (made again with its next pass).
  if (!bitmask && internal::runtime.objects.device) {
    internal::runtime.objects = {};
    const std::unique_lock levels_lock(depth_levels::internal::runtime.mutex);
    depth_levels::internal::runtime.objects = {};
  }
  ++internal::runtime.frame;
  if (bitmask && reconstructing) return -static_cast<float>(1u + (internal::runtime.frame % (1u << 20)));
  return (bitmask && temporal) ? static_cast<float>(internal::runtime.frame % 64) : 0.f;
}

// The game's AO passes (`draws`: the addon's, kept for as long as it is installed), the addon's shader settings
// (`settings`, `settings_size` bytes: its shader_injection, for its own shaders) and the game's sun draws, at whose
// standard ones Sky Light Through Openings copies the ambient cube (`sun_draws`, kept as long; none: no sky). After
// renodx::mods::shader::Use: the replacements' own callbacks (their injection) first.
inline void Install(std::span<const AmbientOcclusionDraw> draws, const void* settings, UINT settings_size,
                    std::span<const light_bounce::SunDraw> sun_draws = {}) {
  {
    const std::unique_lock lock(internal::runtime.mutex);
    internal::runtime.settings = settings;
    internal::runtime.settings_size = settings_size;
  }
  for (const AmbientOcclusionDraw& draw : draws) {
    renodx::utils::command_action::Register(
        OnAmbientOcclusionDraw,
        {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW},
        &draw);
  }
  for (const light_bounce::SunDraw& draw : sun_draws) {
    if (!draw.standard) continue;
    renodx::utils::command_action::Register(
        OnSunDraw,
        {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW},
        &draw);
  }
}

// The game's device is going away: the addon's objects on it with it (the depth levels' too).
inline void OnDestroyDevice(reshade::api::device* device) {
  depth_levels::OnDestroyDevice(device);
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (runtime.objects.device.Get() != native) return;
  runtime.objects = {};
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(OnAmbientOcclusionDraw);
  renodx::utils::command_action::Unregister(OnSunDraw);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.objects = {};
}

}  // namespace twattila::ao_pass
