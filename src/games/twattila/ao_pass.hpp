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
#include <cstddef>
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
// the addon's settings at b13, and at b11 the history's cameras and the view's size (bitmask_ssao.hlsli ao_history_motion):
// - Depth Levels (depth_levels.hpp): before it, of the game's depth (its t0), bound at depth_levels::SLOT.
// - The denoise of NVIDIA's RTXPT sample (d_ao_noise.md 3.1-3.2; NR11's N*): below full resolution, with Temporal Smoothing
//   or the Denoiser, it draws into the addon's target (the result and its distance from the camera, 1 / scale of the size)
//   with the game's draw and a viewport of that size, then the pass's other builds the same way, each reading the one before
//   at t40: the denoiser (the 4 x 4 filter, into the denoised target), the resolve (Temporal Smoothing, at the frame's first
//   draw of the main view: the next history at the AO's size, reading the last one at t42 and this frame's object motion at
//   t43-t45), and the game's draw at its size with the upsample (the same body: the filtered AO upsampled with the last
//   history) into the game's target [NV: RTXPT AORenderer.cpp:275-277, AOTemporalUpscale.hlsl]. Under Ray Reconstruction
//   at Full resolution white noise, straight into the game's target (Update).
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
  // Where the settings hold Update's noise code (bitmask_ssao.hlsli SI.ssao_frame): another view's draw gets the still
  // tile (0) in its own copy. SIZE_MAX: the host's own frame, as it is (Troy's and Pharaoh's HBAO; Rome II's and Thrones of
  // Britannia's until their ports).
  size_t frame_offset = SIZE_MAX;
};

namespace internal {

constexpr UINT SETTINGS_SLOT = 13;
constexpr UINT DEPTH_SLOT = 0;
constexpr UINT INPUT_SLOT = 40;
constexpr UINT HISTORY_SLOT = 42;
constexpr UINT MOTION_SLOT = 43;  // t43-t45: object_motion::Targets' three views
constexpr UINT PREVIOUS_CAMERA_SLOT = 10;
constexpr UINT HISTORY_MOTION_SLOT = 11;
constexpr UINT CAMERA_SLOT = 0;
constexpr UINT SKY_SLOT = 12;

// bitmask_ssao.hlsli ao_history_motion's `ao_history`.
enum class HistoryKind : uint32_t {
  NONE = 0,   // none that counts: this frame's AO alone
  KNOWN = 1,  // the cameras in HistoryConstants
  GAME = 2,   // b0's own camera and the kept one at b10 (a host that does not watch its camera, no jitter)
};

// bitmask_ssao.hlsli ao_history_motion (b11): both frames' view-projections without the jitter (camera_VS_PS's c9-c12
// layout) and this one's inverse with it, for places from this frame's eye (anti_aliasing.hpp HistoryCamerasNow), the last
// camera's place from it, the history's kind, the view's part in full-size pixels and in AO texels, object motion.
struct HistoryConstants {
  std::array<float, 16> view_projection = {};
  std::array<float, 16> previous_view_projection = {};
  std::array<float, 3> previous_camera = {};
  HistoryKind history = HistoryKind::NONE;
  std::array<uint32_t, 2> view_pixels = {};
  std::array<uint32_t, 2> view_texels = {};
  uint32_t object_motion = 0;
  std::array<uint32_t, 3> padding = {};
  std::array<float, 16> inverse_view_projection = {};
};
static_assert(sizeof(HistoryConstants) == 15 * 16);

// The addon's shader made from a pass's bytecode.
struct OwnShader {
  const uint8_t* bytecode = nullptr;
  ComPtr<ID3D11PixelShader> shader;
};

// Made on the game's device, again when it changes (the targets again when the ambient occlusion's size does; each
// when first needed). R16G16: the result and its distance, the histories too.
struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  std::vector<OwnShader> shaders;
  ComPtr<ID3D11Buffer> settings;
  ComPtr<ID3D11Buffer> history_motion;  // HistoryConstants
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
  // Set by the addon every present (Update).
  bool bitmask = false;
  bool temporal = false;  // the history this frame (the row, not under Ray Reconstruction at Full resolution)
  float scale = 1.f;  // the game's size over the ambient occlusion's
  bool denoise = false;  // the filter this frame (the same)
  // The shader draws into the addon's target (bitmask_ssao.hlsli: below full resolution, or with the Temporal Smoothing
  // or Denoiser rows on; not with white noise).
  bool own_targets = false;
  bool temporal_row = false;  // the rows, which the shader's own test reads (another view's draw: own_targets of its own)
  bool denoise_row = false;
  float noise = 0.f;  // the coded frame Update returned (bitmask_ssao.hlsli AmbientNoise)
  bool sky = false;
  uint64_t frame = 0;
  uint64_t sky_frame = 0;  // objects.sky_lighting's
  uint64_t drawn_frame = UINT64_MAX;
  uint64_t resolved_frame = UINT64_MAX;  // the last resolve's (Temporal Smoothing)
  std::array<UINT, 2> resolved_size = {};  // the 3D image's in the game's target then (below it under DLSS)
  float resolved_scale = 0.f;            // the AO's scale then
  uint64_t known_frame = UINT64_MAX;     // the last resolve whose cameras were known (HistoryKind::KNOWN)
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
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> game_motion_views;
  ComPtr<ID3D11ShaderResourceView> game_levels_view;
  ComPtr<ID3D11Buffer> game_constants;
  ComPtr<ID3D11Buffer> game_history_motion;
  bool sky_drawn = false;
  ComPtr<ID3D11Buffer> game_sky;
  bool keep_camera = false;  // the draw stepped the history: its camera kept for the next frame's (HistoryKind::GAME)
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
    // The view's part starts at the targets' corner: the shaders' sizes count from texel 0 (bitmask_ssao.hlsli
    // ao_view_pixels; ruling_ao_arms.md R3). Elsewhere the game's AO.
    std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_viewports = {};
    UINT game_viewport_count = static_cast<UINT>(game_viewports.size());
    native->RSGetViewports(&game_viewport_count, game_viewports.data());
    if (game_viewport_count == 0 || game_viewports[0].TopLeftX != 0.f || game_viewports[0].TopLeftY != 0.f) return {};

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
    // The main view's draw takes this frame's noise and history (d_ao_noise.md 3.1); another view's (the battle portrait, the
    // campaign's small views) the tile standing still, the filter as its row says, no history: its own frame code and its own
    // test of the addon's target, as the shader's (bitmask_ssao.hlsli: a frame below 0 is straight, else the rows). A host
    // that keeps its own frame (no frame_offset) keeps it in every view.
    const bool main_view = frame_history::MainViewport(native);
    const bool own_noise = main_view || draw.frame_offset == SIZE_MAX;
    const float noise = (own_noise ? runtime.noise : 0.f);
    const bool own_targets =
        (own_noise ? runtime.own_targets : (runtime.scale > 1.f || runtime.temporal_row || runtime.denoise_row));
    const bool filtered = (main_view ? runtime.denoise : runtime.denoise_row);
    const bool history_step = main_view && runtime.temporal && runtime.drawn_frame != runtime.frame;
    const ComPtr<ID3D11PixelShader> upsample = (own_targets ? own_shader("ao_upsample", draw.upsample) : nullptr);
    const ComPtr<ID3D11PixelShader> resolve = (history_step ? own_shader("ao_resolve", draw.resolve) : nullptr);
    const ComPtr<ID3D11PixelShader> denoise = (own_targets && filtered ? own_shader("ao_denoise", draw.denoise) : nullptr);
    const UINT settings_bytes = (runtime.settings_size + 15u) & ~15u;
    const auto make_buffer = [&](UINT bytes, ComPtr<ID3D11Buffer>* buffer) {
      if (*buffer) return;
      const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      if (const HRESULT result = device->CreateBuffer(&desc, nullptr, buffer->GetAddressOf()); FAILED(result)) {
        note_failure(std::format("a constant buffer of {} bytes (0x{:08X})", bytes, static_cast<uint32_t>(result)));
      }
    };
    make_buffer(settings_bytes, &objects.settings);
    make_buffer(sizeof(internal::HistoryConstants), &objects.history_motion);
    // The shaders read these from the settings: without their shaders or targets the game's AO.
    if (!bitmask || !objects.settings || !objects.history_motion || (own_targets && !upsample) || (history_step && !resolve)
        || (own_targets && filtered && !denoise)) {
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
      bool made = make(&objects.raw) && (!filtered || make(&objects.denoised));
      if (made && runtime.temporal && !objects.history[1].rtv) {
        made = make(&objects.history[0]) && make(&objects.history[1]);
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

    // The history's cameras from this frame's eye (anti_aliasing.hpp HistoryMotion, after NoteMainCamera told this frame's
    // camera cut there: float32 from the map's origin rounds the motion by 0.008 pixels on average at 1 km, V16) and whether
    // this frame's history counts: written the frame before at the same 3D size and AO scale, no camera cut
    // (camera_cut.hpp, R-2357 b), cameras known in both frames (else, without jitter, the game's own camera and the kept one;
    // under jitter none). Else this frame's AO alone (d_ao_noise.md 3.6).
    // Another draw of the main view in the same frame (none seen): this frame's AO alone.
    const auto render_size = frame_history::RenderSize(target_desc.Width, target_desc.Height);
    std::array<ComPtr<ID3D11ShaderResourceView>, 3> motion_views;
    internal::HistoryConstants history_constants = {
        .view_pixels = {static_cast<uint32_t>(game_viewports[0].Width), static_cast<uint32_t>(game_viewports[0].Height)},
        .view_texels = {static_cast<uint32_t>(std::ceil(game_viewports[0].Width / runtime.scale)),
                        static_cast<uint32_t>(std::ceil(game_viewports[0].Height / runtime.scale))},
    };
    if (history_step) {
      ComPtr<ID3D11Buffer> camera;
      native->PSGetConstantBuffers(internal::CAMERA_SLOT, 1, camera.GetAddressOf());
      anti_aliasing::NoteMainCamera(camera.Get());
      const auto answer = anti_aliasing::HistoryMotion();
      const bool counts = !camera_cut::frame_cut.load(std::memory_order_relaxed) && runtime.resolved_frame + 1 == runtime.frame
                          && runtime.resolved_size == render_size && runtime.resolved_scale == runtime.scale;
      if (answer.cameras && runtime.known_frame + 1 == runtime.frame && counts) {
        history_constants.history = internal::HistoryKind::KNOWN;
      } else if (!answer.cameras && !answer.jittered && objects.previous_camera && counts) {
        history_constants.history = internal::HistoryKind::GAME;
      }
      if (answer.cameras) {
        history_constants.view_projection = answer.cameras->view_projection;
        history_constants.previous_view_projection = answer.cameras->previous_view_projection;
        history_constants.inverse_view_projection = answer.cameras->inverse_view_projection;
        history_constants.previous_camera = answer.cameras->previous_eye;
        runtime.known_frame = runtime.frame;
      }
      motion_views = {answer.motion.redrawn, answer.motion.drawn_motion, answer.motion.drawn_depth};
      history_constants.object_motion = std::ranges::any_of(motion_views, [](const auto& view) { return view != nullptr; }) ? 1u : 0u;
      runtime.resolved_frame = runtime.frame;
      runtime.resolved_size = render_size;
      runtime.resolved_scale = runtime.scale;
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
      pass_dump::Value("ao.resolved_scale", runtime.resolved_scale);
      pass_dump::Value("ao.known_frame", runtime.known_frame);
      pass_dump::Value("ao.noise", noise);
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
      pass_dump::Resource(native, "ao.redrawn", motion_views[0].Get());
      pass_dump::Resource(native, "ao.drawn_motion", motion_views[1].Get());
      pass_dump::Resource(native, "ao.drawn_depth", motion_views[2].Get());
    }
    // No-op in the game, where it is always true; in the replay the game's own draw, nothing of ours set yet.
    if (!pass_dump::Bytes("ao.settings", runtime.settings, runtime.settings_size)) return {};
    if (!pass_dump::Bytes("ao.history_motion", &history_constants, sizeof(history_constants))) return {};
    native->PSGetShader(runtime.game_shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
    native->PSGetConstantBuffers(internal::SETTINGS_SLOT, 1, runtime.game_settings.ReleaseAndGetAddressOf());
    native->PSGetConstantBuffers(internal::HISTORY_MOTION_SLOT, 1, runtime.game_history_motion.ReleaseAndGetAddressOf());
    runtime.padded_settings.assign(settings_bytes, 0u);
    std::memcpy(runtime.padded_settings.data(), runtime.settings, runtime.settings_size);
    // Another view's frame code (above) in its own copy of the settings.
    if (!own_noise && draw.frame_offset + sizeof(noise) <= runtime.settings_size) {
      std::memcpy(runtime.padded_settings.data() + draw.frame_offset, &noise, sizeof(noise));
    }
    native->UpdateSubresource(objects.settings.Get(), 0, nullptr, runtime.padded_settings.data(), 0, 0);
    native->UpdateSubresource(objects.history_motion.Get(), 0, nullptr, &history_constants, 0, 0);
    native->PSSetShader(bitmask.Get(), nullptr, 0);
    native->PSSetConstantBuffers(internal::SETTINGS_SLOT, 1, objects.settings.GetAddressOf());
    native->PSSetConstantBuffers(internal::HISTORY_MOTION_SLOT, 1, objects.history_motion.GetAddressOf());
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
    {
      std::array<ID3D11ShaderResourceView*, 3> game_motion = {};
      native->PSGetShaderResources(internal::MOTION_SLOT, static_cast<UINT>(game_motion.size()), game_motion.data());
      for (size_t index = 0; index < game_motion.size(); ++index) runtime.game_motion_views[index].Attach(game_motion[index]);
    }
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
      // input (no texture bound as both); then the game's draw with the upsample reading the filtered AO at t40 and the last
      // history at t42, with the game's viewports, targets and blending.
      const D3D11_VIEWPORT viewport = {
          .Width = static_cast<float>(history_constants.view_texels[0]),
          .Height = static_cast<float>(history_constants.view_texels[1]),
          .MinDepth = game_viewports[0].MinDepth,
          .MaxDepth = game_viewports[0].MaxDepth,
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
      if (filtered) {
        pass("ao_denoise", objects.denoised, denoise.Get(), current);
        current = objects.denoised.srv.Get();
      }
      // The last history (kind NONE: its texels unread) and this frame's object motion, for the resolve and the upsample
      // alike; the resolve writes the next.
      if (history_step) {
        std::array<ID3D11ShaderResourceView*, 3> motion = {motion_views[0].Get(), motion_views[1].Get(), motion_views[2].Get()};
        native->PSSetShaderResources(internal::MOTION_SLOT, static_cast<UINT>(motion.size()), motion.data());
        ID3D11ShaderResourceView* history[] = {objects.history[objects.history_index].srv.Get()};
        native->PSSetShaderResources(internal::HISTORY_SLOT, 1, history);
        ID3D11Buffer* previous_camera[] = {objects.previous_camera.Get()};
        native->PSSetConstantBuffers(internal::PREVIOUS_CAMERA_SLOT, 1, previous_camera);
        objects.history_index ^= 1;
        pass("ao_resolve", objects.history[objects.history_index], resolve.Get(), current);
      }

      native->RSSetViewports(game_viewport_count, game_viewports.data());
      native->OMSetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(),
                                 game_depth.Get());
      native->OMSetBlendState(game_blend.Get(), game_blend_factor.data(), game_sample_mask);
      native->PSSetShaderResources(internal::INPUT_SLOT, 1, &current);
      native->PSSetShader(upsample.Get(), nullptr, 0);
    }
    runtime.drawn_frame = runtime.frame;
    runtime.keep_camera = history_step;

    // After the draw: this frame's camera for the next (Temporal Smoothing), and the game's bindings back.
    return {
        .post_callback = [](Context& post, const void*) {
          auto* post_native = internal::NativeContext(post.cmd_list);
          if (post_native == nullptr) return;
          pass_dump::End(post_native);
          auto& post_runtime = internal::runtime;
          const std::unique_lock post_lock(post_runtime.mutex);
          auto& post_objects = post_runtime.objects;
          if (post_runtime.keep_camera && post_objects.device) {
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
          std::array<ID3D11ShaderResourceView*, 3> game_motion = {};
          for (size_t index = 0; index < game_motion.size(); ++index) game_motion[index] = post_runtime.game_motion_views[index].Get();
          post_native->PSSetShaderResources(internal::MOTION_SLOT, static_cast<UINT>(game_motion.size()), game_motion.data());
          post_native->PSSetShaderResources(depth_levels::SLOT, 1, post_runtime.game_levels_view.GetAddressOf());
          post_native->PSSetConstantBuffers(internal::PREVIOUS_CAMERA_SLOT, 1,
                                            post_runtime.game_constants.GetAddressOf());
          post_native->PSSetConstantBuffers(internal::HISTORY_MOTION_SLOT, 1, post_runtime.game_history_motion.GetAddressOf());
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
          post_runtime.game_motion_views = {};
          post_runtime.game_levels_view.Reset();
          post_runtime.game_constants.Reset();
          post_runtime.game_history_motion.Reset();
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
// Openings; returns the noise's coded frame for the shader (bitmask_ssao.hlsli AmbientNoise), d_ao_noise.md 3.1:
// - Ray Reconstruction at Full resolution: white noise, new in every pixel and frame (-1 - frame, repeating after 2^20),
//   raw and straight into the game's target, no filter and no history of ours whatever the rows say [NV: DLSS-RR
//   Integration Guide 3.5 Sampling and Noise, printed p21: inputs with minimal correlation spatially and temporally, white
//   noise or a high-quality hash, no sampling pattern shared across the screen; p22: RR "allows turning off other
//   denoising passes"] (NR11 W2: arm W).
// - Otherwise, Ray Reconstruction below Full included (NVIDIA's RTXPT keeps GTAO's filter and history there,
//   IntroSample.cpp:182-195; NR11 R2: N* SAME as N-L there): the 4 x 4 tile, its 6 turns (1 + frame % 24) while Temporal
//   Smoothing settles them, else still (0) [NV: RTXPT GTAOPass.hlsl:28, :86; XeGTAO turns its noise only "when TAA is
//   available", XeGTAO.h:149], the filter and the history as their rows say. The same for every anti-aliasing and upscaler.
// `bridge.reconstructing` alone, not NRD's (rt_core.hpp's nrd_ambient says NRD was asked for the rays' AO, and this one is
// drawn exactly where no rays were traced lately: dlaa_bridge.hpp AmbientDenoisedElsewhere is the rays' question).
// The shader's own test of the addon's target is the same (bitmask_ssao.hlsli): own_targets.
inline float Update(bool bitmask, bool temporal, float scale, bool denoise, bool sky = false) {
  const bool reconstructing = dlaa_bridge::bridge.reconstructing;
  const std::unique_lock lock(internal::runtime.mutex);
  auto& runtime = internal::runtime;
  runtime.bitmask = bitmask;
  runtime.scale = std::max(scale, 1.f);
  const bool white = bitmask && reconstructing && runtime.scale == 1.f;
  runtime.temporal = bitmask && temporal && !white;
  runtime.denoise = bitmask && denoise && !white;
  runtime.temporal_row = temporal;
  runtime.denoise_row = denoise;
  runtime.own_targets = bitmask && !white && (runtime.scale > 1.f || temporal || denoise);
  runtime.sky = bitmask && sky;
  // Off: no copy kept.
  if (!runtime.sky) {
    runtime.objects.sky_lighting.Reset();
  }
  // Off: its memory and its depth levels' back (made again with its next pass).
  if (!bitmask && runtime.objects.device) {
    runtime.objects = {};
    const std::unique_lock levels_lock(depth_levels::internal::runtime.mutex);
    depth_levels::internal::runtime.objects = {};
  }
  ++runtime.frame;
  runtime.noise = 0.f;
  if (white) {
    runtime.noise = -static_cast<float>(1u + (runtime.frame % (1u << 20)));
  } else if (runtime.temporal) {
    runtime.noise = static_cast<float>(1u + (runtime.frame % 24u));
  }
  return runtime.noise;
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
