/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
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
#include "../../utils/resource.hpp"
#include "./anti_aliasing.hpp"
#include "./camera_cut.hpp"
#include "./depth_levels.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_history.hpp"
#include "./light_bounce.hpp"
#include "./noise.h"
#include "./object_motion.hpp"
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
// - The lights' read (d_ao_noise.md 3.7, OnOwnBlurDraw): where the AO target holds ours, the game's half-size blurs are left
//   out and the lights read the target's view part at its size.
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
  // the traces): under Path-Traced Ambient they are left out, that target cleared white (rt_scene.hpp OnAmbientBlurDraw);
  // where the target holds ours, left out and its views read ours (OnOwnBlurDraw: the host's use_resource_cloning on).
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
constexpr std::array<FLOAT, 4> WHITE = {1.f, 1.f, 1.f, 1.f};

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
  UINT width = 0;  // the targets': the main view's, or a larger other view's
  UINT height = 0;
  std::array<UINT, 2> main_size = {};  // the main view's share of them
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
  // The main view's last AO draw (another view's, drawn before it in a frame, leaves its history step to it).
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
  // The lights' read (OnOwnBlurDraw): the rays' AO stands alone in the game's target (Update), the frame whose last AO draw
  // left ours in its target (GT-VBAO in the main view, or the rays' AO alone that RR or NRD denoises, d_ao_noise.md 3.9),
  // that target (held until the present) and the view's part in it, and the frame whose blur_x was left out.
  bool rays_alone = false;
  uint64_t ours_frame = UINT64_MAX;
  ComPtr<ID3D11Resource> ao_target;
  ComPtr<ID3D11ShaderResourceView> ao_picture;  // the view of a target of ours (NoteOurs), null of the game's
  std::array<UINT, 2> ao_view = {};
  uint64_t left_out_frame = UINT64_MAX;
#if defined(RENODX_TW_TRACED_GI_FORM)
  // The frame whose main view's pass is left white for the shared march (light_bounce.hpp SharesMask), the one whose last pass is (the
  // blurs after it are that pass's), and whether the last present found it on (Update).
  uint64_t white_frame = UINT64_MAX;
  uint64_t open_frame = UINT64_MAX;
  bool shared = false;
#endif
};

static Runtime runtime;

constexpr UINT BLUR_SLOTS = 2;  // the blurs' reads: t0 (the AO, or blur_x's target), t1 (the depth); every host's bytes

// One of blur_y's target's views and `result`'s view given to it as its clone (utils::resource ResourceViewInfo::clone):
// ours until the game's view goes (resource_upgrade.hpp OnAfterDestroy frees it then, by the clone's own entry) or it is
// taken back.
struct LightClone {
  uint64_t view = 0;
  uint64_t clone = 0;
};

// The lights' read (d_ao_noise.md 3.7) [OURS-9: the engine's lights read a half-size texture; NVIDIA's sample owns its light
// pass and reads the full-size AO, the swap gives the same read]: where the AO target holds ours the game's blurs are left
// out and blur_y's target's views read `result` (the target's view part, as the lights read blur_y's whole texture)
// through RenoDX's view clones, which resource_upgrade.hpp OnPushDescriptors binds wherever the game binds the view: no
// shader list. The chain is learned at a frame whose blurs ran: blur_x reading the AO target, blur_y reading blur_x's
// target; used while blur_x reads exactly those views (t0, t1, its target) and blur_y its noted ones; a noted view gone, the
// device or the view part changed, any view with another clone: the game's blurs, learned again. Outside
// Runtime::objects, which Update empties while GT-VBAO is off. utils::resource calls OnLightViewGone inside its map's
// locks: this mutex is taken after those and never held while taking one.
struct LightRead {
  std::shared_mutex mutex;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Texture2D> result;
  bool on = false;  // the clones are read (SetLightRead)
  uint64_t learned_frame = UINT64_MAX;
  bool known = false;
  bool stale = false;     // a noted view went, or a view of blur_y's target came without an entry
  bool unusable = false;  // a view of blur_y's target with another clone, or a clone not made
  HRESULT failure = S_OK;  // the last view or texture of ours that could not be made
  uint64_t ao_target = 0;  // identities, no references held
  std::array<UINT, 2> view = {};
  uint64_t blur_x_target = 0;
  uint64_t blur_target = 0;                         // blur_y's: its views get result's
  std::array<uint64_t, 2 * (BLUR_SLOTS + 1)> noted = {};  // blur_x's views (t0, t1, target), then blur_y's
  std::vector<LightClone> clones;
};

static LightRead light_read;
// Said once (OnOwnBlurDraw): the blurs changed between blur_x and blur_y.
static std::atomic_bool blurs_changed_said = false;
// The frames in a row whose blur_y's target had no view of ours (OnOwnBlurDraw). The first of a start have none yet: its views come
// with the lights that read it. Said at GAME_BLUR_FRAMES, once.
static std::atomic_uint32_t game_blur_frames = 0;
constexpr uint32_t GAME_BLUR_FRAMES = 600;

// A shader resource view of blur_y's target gets a view of `result` as its clone, read while the lights' read is on; one
// with another clone makes the chain unusable. Outside utils::resource's locks: the learning's walk over blur_y's
// target's views, and ReShade's view init (OnInitLightView). The clone gets its own entry before it is given, as
// resource_upgrade.hpp CloneResourceView's clones do: that entry, written over whatever entry its address kept (a gone
// view's), is what resource_upgrade's OnAfterDestroy finds and frees with the game's view. False: the view has no entry.
inline bool CloneLightView(reshade::api::resource_view view) {
  namespace resource = renodx::utils::resource;
  std::optional<resource::ResourceViewInfo> game;
  resource::GetResourceViewInfo(view, [&game](const resource::ResourceViewInfo& info) { game = info; });
  if (!game.has_value()) return false;
  if (game->destroyed || game->is_clone || game->usage != reshade::api::resource_usage::shader_resource) return true;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Texture2D> result;
  {
    const std::shared_lock lock(light_read.mutex);
    if (light_read.blur_target == 0u || game->original_resource.handle != light_read.blur_target) return true;
    device = light_read.device;
    result = light_read.result;
  }
  if (!result) {
    const std::unique_lock lock(light_read.mutex);
    light_read.unusable = true;
    return true;
  }
  ComPtr<ID3D11ShaderResourceView> clone;
  if (const HRESULT made = device->CreateShaderResourceView(result.Get(), nullptr, clone.GetAddressOf()); FAILED(made)) {
    const std::unique_lock lock(light_read.mutex);
    light_read.unusable = true;
    light_read.failure = made;
    return true;
  }
  D3D11_TEXTURE2D_DESC result_desc = {};
  result->GetDesc(&result_desc);
  const reshade::api::resource_view made = {reinterpret_cast<uint64_t>(clone.Get())};
  resource::UpsertResourceViewInfo(made, [&](resource::ResourceViewInfo* info, bool) {
    *info = {
        .device = game->device,
        .desc = reshade::api::resource_view_desc(reshade::api::resource_view_type::texture_2d,
                                                 static_cast<reshade::api::format>(result_desc.Format), 0, 1, 0, 1),
        .fallback_desc = game->desc,
        .view = made,
        .fallback = view,
        .original_resource = game->original_resource,
        .clone_resource = {reinterpret_cast<uint64_t>(result.Get())},
        .usage = game->usage,
        .is_clone = true,
    };
  });
  bool given = false;
  resource::UpdateResourceViewInfo(view, [&](resource::ResourceViewInfo* info) {
    if (info->destroyed || info->original_resource.handle != game->original_resource.handle) return;
    const std::unique_lock lock(light_read.mutex);
    if (light_read.blur_target != info->original_resource.handle || light_read.result != result) return;
    if (info->clone.handle != 0u || info->clone_enabled) {
      // Ours already (the walk and the view's init met), or another's.
      light_read.unusable = light_read.unusable || std::ranges::none_of(light_read.clones, [info](const LightClone& held) {
                              return held.view == info->view.handle && held.clone == info->clone.handle;
                            });
      return;
    }
    info->clone = made;
    info->clone_enabled = light_read.on;
    light_read.clones.push_back({.view = view.handle, .clone = made.handle});
    given = true;
  });
  if (given) {
    clone.Detach();
  } else {
    resource::UpdateResourceViewInfo(made, [](resource::ResourceViewInfo* info) { info->destroyed = true; });
  }
  return true;
}

// ReShade's view init, after utils::resource's (Install comes after its Use): a view of blur_y's target made after the
// learning gets its clone at once (a light may read it this frame); one without an entry is learned again.
inline void OnInitLightView(reshade::api::device* /*device*/, reshade::api::resource resource,
                            reshade::api::resource_usage /*usage*/, const reshade::api::resource_view_desc& /*desc*/,
                            reshade::api::resource_view view) {
  {
    const std::shared_lock lock(light_read.mutex);
    if (light_read.blur_target == 0u || resource.handle != light_read.blur_target) return;
  }
  if (CloneLightView(view)) return;
  const std::unique_lock lock(light_read.mutex);
  light_read.stale = true;
}

// utils::resource's view destroy: a noted view gone (learned again); a clone's game view gone (its clone freed with it).
inline void OnLightViewGone(renodx::utils::resource::ResourceViewInfo* info) {
  const std::unique_lock lock(light_read.mutex);
  light_read.stale = light_read.stale || std::ranges::find(light_read.noted, info->view.handle) != light_read.noted.end();
  std::erase_if(light_read.clones, [info](const LightClone& clone) { return clone.view == info->view.handle; });
}

// The one place the lights' read switches: off at every present and each blur_x that is not left out, on at blur_y's place
// once `result` holds this frame's AO (OnOwnBlurDraw).
inline void SetLightRead(bool on) {
  std::vector<LightClone> clones;
  {
    const std::unique_lock lock(light_read.mutex);
    if (light_read.on == on) return;
    light_read.on = on;
    clones = light_read.clones;
  }
  for (const LightClone& clone : clones) {
    renodx::utils::resource::UpdateResourceViewInfo({clone.view}, [&](renodx::utils::resource::ResourceViewInfo* info) {
      if (!info->destroyed && info->clone.handle == clone.clone) {
        info->clone_enabled = on;
      }
    });
  }
}

// The clones taken back from the game's views and freed (a game view gone or made again: freed with it already); with
// `forget`, `result` and the chain too.
inline void TakeBackLightViews(bool forget) {
  std::vector<LightClone> clones;
  {
    const std::unique_lock lock(light_read.mutex);
    clones.swap(light_read.clones);
    light_read.on = false;
    light_read.blur_target = 0u;
    light_read.known = false;
    if (forget) {
      light_read.device.Reset();
      light_read.result.Reset();
      light_read.learned_frame = UINT64_MAX;
    }
  }
  for (const LightClone& clone : clones) {
    bool taken = false;
    renodx::utils::resource::UpdateResourceViewInfo({clone.view}, [&](renodx::utils::resource::ResourceViewInfo* info) {
      taken = !info->destroyed && info->clone.handle == clone.clone;
      if (!taken) return;
      info->clone = {0u};
      info->clone_enabled = false;
    });
    if (!taken) continue;
    // Its entry ended first (CloneResourceView's way): the address may be the next view's.
    renodx::utils::resource::UpdateResourceViewInfo({clone.clone}, [](renodx::utils::resource::ResourceViewInfo* info) {
      info->destroyed = true;
    });
    reinterpret_cast<IUnknown*>(clone.clone)->Release();
  }
}

inline ID3D11DeviceContext* NativeContext(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return nullptr;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return nullptr;
  return native;
}

}  // namespace internal

// The addon's AO in place of a pass's draw (`draw`'s builds) whose bindings are on `native` now: the depth at t0 with its
// sampler, the camera at b0, the pass's own constants its builds read, one single-sampled target, the view's part at its corner
// (OnAmbientOcclusionDraw: the game's draw; ao_at_sun.hpp: one of the addon's own). True: the addon's earlier passes drawn
// (each with `arguments`) and the last one bound: the caller's draw writes the target, then EndPass. False: nothing changed.
template <typename Arguments>
inline bool BeginPass(ID3D11DeviceContext* native, const AmbientOcclusionDraw& draw, const Arguments& arguments) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  // Ours in its target after this draw (the lights' read): set below where it is.
  runtime.ours_frame = UINT64_MAX;
#if defined(RENODX_TW_TRACED_GI_FORM)
  runtime.open_frame = UINT64_MAX;  // the blurs after it are of this pass
#endif
  if ((!runtime.bitmask && !runtime.rays_alone) || runtime.settings == nullptr) return false;

  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_target_pointers = {};
  ComPtr<ID3D11DepthStencilView> game_depth;
  native->OMGetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(),
                             game_depth.GetAddressOf());
  for (size_t index = 0; index < game_targets.size(); ++index) game_targets[index].Attach(game_target_pointers[index]);
  // Its one target (the ambient occlusion), single-sampled.
  if (!game_targets[0] || game_targets[1]) return false;
  ComPtr<ID3D11Resource> target_resource;
  game_targets[0]->GetResource(target_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> target_texture;
  if (FAILED(target_resource.As(&target_texture))) return false;
  D3D11_TEXTURE2D_DESC target_desc = {};
  target_texture->GetDesc(&target_desc);
  if (target_desc.SampleDesc.Count != 1) return false;
  ComPtr<ID3D11BlendState> game_blend;
  std::array<FLOAT, 4> game_blend_factor = {};
  UINT game_sample_mask = 0;
  native->OMGetBlendState(game_blend.GetAddressOf(), game_blend_factor.data(), &game_sample_mask);
  // The view's part starts at the targets' corner: the shaders' sizes count from texel 0 (bitmask_ssao.hlsli
  // ao_view_pixels; ruling_ao_arms.md R3). Elsewhere the game's AO.
  std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_viewports = {};
  UINT game_viewport_count = static_cast<UINT>(game_viewports.size());
  native->RSGetViewports(&game_viewport_count, game_viewports.data());
  if (game_viewport_count == 0 || game_viewports[0].TopLeftX != 0.f || game_viewports[0].TopLeftY != 0.f) return false;
  const std::array<UINT, 2> view_pixels = {static_cast<UINT>(game_viewports[0].Width),
                                           static_cast<UINT>(game_viewports[0].Height)};
  const bool main_view = frame_history::MainViewport(native);
  // The rays' AO alone, in the main view and denoised by Ray Reconstruction or NRD: ours in the target after the game's
  // draw (rt_scene.hpp multiplies it in at its post callback).
  if (!runtime.bitmask) {
    if (main_view && dlaa_bridge::AmbientDenoisedElsewhere()) {
      runtime.ours_frame = runtime.frame;
      runtime.ao_target = target_resource;
      runtime.ao_picture.Reset();
      runtime.ao_view = view_pixels;
    }
    return false;
  }

  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  auto& objects = runtime.objects;
  if (objects.device != device) {
    objects = {};
    objects.device = device;
  }
  // The addon's shaders for this pass and its settings buffer (made once on the device; without them the game's AO).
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
    if (const HRESULT result = device->CreatePixelShader(bytecode.data(), bytecode.size(), nullptr, shader.GetAddressOf());
        FAILED(result)) {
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
  // std::addressof: ComPtr's own & would release the kept buffer first.
  make_buffer(settings_bytes, std::addressof(objects.settings));
  make_buffer(sizeof(internal::HistoryConstants), std::addressof(objects.history_motion));
  // The shaders read these from the settings: without their shaders or targets the game's AO.
  if (!bitmask || !objects.settings || !objects.history_motion || (own_targets && !upsample) || (history_step && !resolve)
      || (own_targets && filtered && !denoise)) {
    return false;
  }
  const auto render_size = frame_history::RenderSize(target_desc.Width, target_desc.Height);
  if (own_targets) {
    // The 3D image's size, not the game's texture's: below 100% it lies in its corner alone [NV: RTXPT AORenderer.cpp
    // OnRenderTargetsRecreated, the render size's]. The shaders read them inside ao_view_texels. Another view's larger one
    // stays until the main view's size changes: no new textures at each of the frame's draws.
    const auto ao_size = [&](UINT pixels) { return static_cast<UINT>(std::ceil(pixels / runtime.scale)); };
    if (const std::array<UINT, 2> main_size = {ao_size(render_size[0]), ao_size(render_size[1])}; objects.main_size != main_size) {
      objects.main_size = main_size;
      objects.width = 0;
      objects.height = 0;
    }
    const UINT ao_width = std::max({objects.width, objects.main_size[0], ao_size(view_pixels[0])});
    const UINT ao_height = std::max({objects.height, objects.main_size[1], ao_size(view_pixels[1])});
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
        if (history.rtv) {
          native->ClearRenderTargetView(history.rtv.Get(), NOTHING);
        }
      }
    }
    if (!made) {
      note_failure(std::format("its targets at {} x {}", ao_width, ao_height));
      objects.width = 0;
      objects.height = 0;
      return false;
    }
  }

  // Pass dump (test only): the game's draw with the inputs and the CPU state the replay sets, as the draw found it (before
  // the history step below moves the resolve's counters on), the outputs before and, at the post callback, after (the
  // game's target too: a draw-hosted pass).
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
    pass_dump::Value("ao.history_index", objects.history_index);
    pass_dump::Value("frame_history.effect_share", frame_history::effect_share.load());
  }

  // The history's cameras from this frame's eye (anti_aliasing.hpp HistoryCamerasNow, its b0 one of the main camera's
  // uploads this frame, after NoteMainCamera told this frame's camera cut there: float32 from the map's origin rounds the
  // motion by 0.008 pixels on average at 1 km, V16), this frame's object motion (object_motion::Target) and whether this
  // frame's history counts: written the frame before at the same 3D size and AO scale, no camera cut (camera_cut.hpp,
  // R-2357 b), cameras known in both frames (else, without jitter, the game's own camera and the kept one; under jitter
  // none). Else this frame's AO alone (d_ao_noise.md 3.6).
  // Another draw of the main view in the same frame (none seen): this frame's AO alone.
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> motion_views;
  internal::HistoryConstants history_constants = {
      .view_pixels = view_pixels,
      .view_texels = {static_cast<uint32_t>(std::ceil(game_viewports[0].Width / runtime.scale)),
                      static_cast<uint32_t>(std::ceil(game_viewports[0].Height / runtime.scale))},
  };
  if (history_step) {
    ComPtr<ID3D11Buffer> camera;
    native->PSGetConstantBuffers(internal::CAMERA_SLOT, 1, camera.GetAddressOf());
    anti_aliasing::NoteMainCamera(camera.Get());
    const anti_aliasing::HistoryNow now = anti_aliasing::HistoryCamerasNow(camera.Get());
    const bool counts = !camera_cut::frame_cut.load(std::memory_order_relaxed) && runtime.resolved_frame + 1 == runtime.frame
                        && runtime.resolved_size == render_size && runtime.resolved_scale == runtime.scale;
    if (now.cameras && runtime.known_frame + 1 == runtime.frame && counts) {
      history_constants.history = internal::HistoryKind::KNOWN;
    } else if (!now.cameras && !now.jittered && objects.previous_camera && counts) {
      history_constants.history = internal::HistoryKind::GAME;
    }
    if (now.cameras) {
      history_constants.view_projection = now.cameras->view_projection;
      history_constants.previous_view_projection = now.cameras->previous_view_projection;
      history_constants.inverse_view_projection = now.cameras->inverse_view_projection;
      history_constants.previous_camera = now.cameras->previous_eye;
      runtime.known_frame = runtime.frame;
    }
    // Whole for what the AO's depth holds: the game copies the main depth for it just before its draw, and every draw
    // that writes motion does it at its own draw; the few after it (forward rigid draws, the ocean) are not in that copy.
    // Ten recorded frames show it (ruling_ao2.md Z8: lanes\work\AO2\z8\z8_order.txt).
    const object_motion::Targets motion = object_motion::Target(native, now.frame);
    motion_views = {motion.redrawn, motion.drawn_motion, motion.drawn_depth};
    history_constants.object_motion =
        (std::ranges::any_of(motion_views, [](const auto& view) { return view != nullptr; }) ? 1u : 0u);
    runtime.resolved_frame = runtime.frame;
    runtime.resolved_size = render_size;
    runtime.resolved_scale = runtime.scale;
  }

  if (pass_dump::Recording()) {
    pass_dump::Resource(native, "ao.sky_lighting", objects.sky_lighting.Get());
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
    const std::shared_lock light_lock(internal::light_read.mutex);
    pass_dump::Resource(native, "ao.result", internal::light_read.result.Get());
  }
  // No-op in the game, where it is always true; in the replay the game's own draw, nothing of ours set yet.
  if (!pass_dump::Bytes("ao.settings", runtime.settings, runtime.settings_size)) return false;
  if (!pass_dump::Bytes("ao.history_motion", &history_constants, sizeof(history_constants))) return false;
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
    for (size_t index = 0; index < game_motion.size(); ++index) {
      runtime.game_motion_views[index].Attach(game_motion[index]);
    }
  }
  native->PSGetShaderResources(depth_levels::SLOT, 1, runtime.game_levels_view.ReleaseAndGetAddressOf());
  native->PSGetConstantBuffers(internal::PREVIOUS_CAMERA_SLOT, 1, runtime.game_constants.ReleaseAndGetAddressOf());

  ComPtr<ID3D11ShaderResourceView> depth_view;
  native->PSGetShaderResources(internal::DEPTH_SLOT, 1, depth_view.GetAddressOf());
  if (depth_view) {
    // depth_levels.hpp's dispatches, marked here (Build puts the compute bindings back: no uses.tsv rows).
    const pass_timing::OwnPass mark(native, "depth_levels", pass_timing::Stage::NONE);
    // The view's share of the target is its share of the depth: past it no sample reads.
    const ComPtr<ID3D11ShaderResourceView> levels =
        depth_levels::Build(native, depth_view.Get(), {game_viewports[0].Width / target_desc.Width, game_viewports[0].Height / target_desc.Height});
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
      frame_history::DrawAgain(native, arguments);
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
  runtime.keep_camera = history_step;
  if (main_view) {
    runtime.drawn_frame = runtime.frame;
    runtime.ours_frame = runtime.frame;
    runtime.ao_target = target_resource;
    runtime.ao_picture.Reset();
    runtime.ao_view = view_pixels;
  }
  return true;
}

// After BeginPass's draw: this frame's camera for the next (Temporal Smoothing), and the bindings back.
inline void EndPass(ID3D11DeviceContext* native) {
  pass_dump::End(native);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  if (runtime.keep_camera && objects.device) {
    ComPtr<ID3D11Buffer> camera;
    native->PSGetConstantBuffers(internal::CAMERA_SLOT, 1, camera.GetAddressOf());
    if (camera) {
      frame_history::KeepCamera(objects.device.Get(), native, camera.Get(), std::addressof(objects.previous_camera));
    }
  }
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> restored = {};
  for (size_t index = 0; index < restored.size(); ++index) {
    restored[index] = runtime.game_targets[index].Get();
  }
  native->OMSetRenderTargets(static_cast<UINT>(restored.size()), restored.data(), runtime.game_depth.Get());
  native->OMSetBlendState(runtime.game_blend.Get(), runtime.game_blend_factor.data(), runtime.game_sample_mask);
  native->PSSetShader(runtime.game_shader.Get(), nullptr, 0);
  native->PSSetConstantBuffers(internal::SETTINGS_SLOT, 1, runtime.game_settings.GetAddressOf());
  native->PSSetShaderResources(internal::INPUT_SLOT, 1, runtime.game_input_view.GetAddressOf());
  native->PSSetShaderResources(internal::HISTORY_SLOT, 1, runtime.game_history_view.GetAddressOf());
  std::array<ID3D11ShaderResourceView*, 3> game_motion = {};
  for (size_t index = 0; index < game_motion.size(); ++index) {
    game_motion[index] = runtime.game_motion_views[index].Get();
  }
  native->PSSetShaderResources(internal::MOTION_SLOT, static_cast<UINT>(game_motion.size()), game_motion.data());
  native->PSSetShaderResources(depth_levels::SLOT, 1, runtime.game_levels_view.GetAddressOf());
  native->PSSetConstantBuffers(internal::PREVIOUS_CAMERA_SLOT, 1, runtime.game_constants.GetAddressOf());
  native->PSSetConstantBuffers(internal::HISTORY_MOTION_SLOT, 1, runtime.game_history_motion.GetAddressOf());
  if (runtime.sky_drawn) {
    native->PSSetConstantBuffers(internal::SKY_SLOT, 1, runtime.game_sky.GetAddressOf());
    runtime.game_sky.Reset();
  }
  runtime.game_targets = {};
  runtime.game_depth.Reset();
  runtime.game_blend.Reset();
  runtime.game_shader.Reset();
  runtime.game_settings.Reset();
  runtime.game_input_view.Reset();
  runtime.game_history_view.Reset();
  runtime.game_motion_views = {};
  runtime.game_levels_view.Reset();
  runtime.game_constants.Reset();
  runtime.game_history_motion.Reset();
}

constexpr auto OnAmbientOcclusionDraw = []<typename T, typename Context>(
                                            Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    auto* native = internal::NativeContext(command.cmd_list);
#if defined(RENODX_TW_TRACED_GI_FORM)
    // Not left out here: that would end the list of its hooks, and rt_scene.hpp's, which starts the frame's rays, comes after this one
    // (OnSharedAmbientDraw behind it).
    if (native != nullptr && light_bounce::SharesMask() && frame_history::MainViewport(native)) {
      // At 100% every view before the tone mapper passes for the main one: a smaller one (a portrait) keeps a pass of its own, as
      // ao_at_sun.hpp gives it no open share.
      UINT viewport_count = 1;
      D3D11_VIEWPORT viewport = {};
      native->RSGetViewports(&viewport_count, &viewport);
      const std::array<uint32_t, 2> display = anti_aliasing::DisplaySize();
      const std::array<UINT, 2> view_size = frame_history::RenderSize(display[0], display[1]);
      if (viewport.Width == static_cast<float>(view_size[0]) && viewport.Height == static_cast<float>(view_size[1])) {
        const std::unique_lock lock(internal::runtime.mutex);
        internal::runtime.ours_frame = UINT64_MAX;
        internal::runtime.white_frame = internal::runtime.frame;
        internal::runtime.open_frame = internal::runtime.frame;
        return {};
      }
    }
#endif
    if (native == nullptr || !BeginPass(native, command.template GetCallbackData<T>(), command.arguments)) return {};
    return {.post_callback = [](Context& post, const void*) {
      if (auto* post_native = internal::NativeContext(post.cmd_list); post_native != nullptr) {
        EndPass(post_native);
      }
    }};
  }
};

#if defined(RENODX_TW_TRACED_GI_FORM)
// The main view's AO pass of the game while the Light Bounce's march gives the open share (light_bounce.hpp SharesMask): white, for
// its readers that ours does not reach. After every other hook of the pass (InstallShared).
constexpr auto OnSharedAmbientDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  {
    const std::shared_lock lock(internal::runtime.mutex);
    if (internal::runtime.open_frame != internal::runtime.frame) return {};
  }
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr) return {};
  ComPtr<ID3D11RenderTargetView> target;
  native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  if (!target) return {};
  native->ClearRenderTargetView(target.Get(), internal::WHITE.data());
  return {.bypass = true};
};
#endif

// The game's blurs of the AO target (AmbientOcclusionDraw::blurs; internal::LightRead), where it holds ours this frame
// (OnAmbientOcclusionDraw: GT-VBAO in the main view, or the rays' AO alone that RR or NRD denoises; the game's own AO and
// the rays' AO that nobody denoises keep their blur): blur_x left out; blur_y left out, the AO target's view part copied
// into `result` at its place (after rt_scene's multiply of the rays' AO, at the AO draw's post callback) and the lights'
// read on. Registered before rt_scene.hpp's OnAmbientBlurDraw (Path-Traced Ambient: never ours here, so it runs as before).
constexpr auto OnOwnBlurDraw = []<typename T, typename Context>(
                                   Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    auto* native = internal::NativeContext(command.cmd_list);
    if (native == nullptr) return {};
    auto& runtime = internal::runtime;
    auto& light = internal::light_read;
    const std::unique_lock lock(runtime.mutex);
#if defined(RENODX_TW_TRACED_GI_FORM)
    // Of the pass that is left white: as rt_scene.hpp OnAmbientBlurDraw.
    if (runtime.open_frame == runtime.frame) {
      if (command.matched_shader_hash == command.template GetCallbackData<T>().blurs[1]) {
        ComPtr<ID3D11RenderTargetView> last_target;
        native->OMGetRenderTargets(1, last_target.GetAddressOf(), nullptr);
        if (!last_target) return {};
        native->ClearRenderTargetView(last_target.Get(), internal::WHITE.data());
      }
      return {.bypass = true};
    }
#endif
    const auto handle = [](IUnknown* object) { return reinterpret_cast<uint64_t>(object); };
    const auto resource_of = [](ID3D11View* view) {
      ComPtr<ID3D11Resource> resource;
      if (view != nullptr) {
        view->GetResource(resource.GetAddressOf());
      }
      return resource;
    };
    std::array<ID3D11ShaderResourceView*, internal::BLUR_SLOTS> reads = {};
    native->PSGetShaderResources(0, internal::BLUR_SLOTS, reads.data());
    std::array<ComPtr<ID3D11ShaderResourceView>, internal::BLUR_SLOTS> held_reads;
    for (size_t slot = 0; slot < reads.size(); ++slot) held_reads[slot].Attach(reads[slot]);
    ComPtr<ID3D11RenderTargetView> target;
    native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
    const std::array<uint64_t, internal::BLUR_SLOTS + 1> views = {handle(reads[0]), handle(reads[1]), handle(target.Get())};
    const ComPtr<ID3D11Resource> input = resource_of(reads[0]);
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    const bool ours = runtime.ours_frame == runtime.frame;

    if (command.matched_shader_hash != command.template GetCallbackData<T>().blurs[1]) {
      // blur_x: left out where it reads exactly the noted views of the noted target and view part; else the game's, the
      // chain learned again from this frame's blurs where they blur ours (where they do not, as another view's or the
      // game's AO, the chain is kept for the next frame that is ours).
      bool same = false;
      {
        const std::unique_lock light_lock(light.mutex);
        same = ours && light.known && !light.stale && !light.unusable && light.device == device
               && light.ao_target == handle(runtime.ao_target.Get())
               && light.view == runtime.ao_view && std::ranges::equal(views, std::span(light.noted).first(views.size()));
        if (!same && ours) {
          light.known = false;
          light.stale = false;
          light.learned_frame = ((input == runtime.ao_target && target) ? runtime.frame : UINT64_MAX);
          light.ao_target = handle(runtime.ao_target.Get());
          light.view = runtime.ao_view;
          light.blur_x_target = handle(resource_of(target.Get()).Get());
          light.noted = {views[0], views[1], views[2]};
        }
      }
      runtime.left_out_frame = (same ? runtime.frame : UINT64_MAX);
      if (same) return {.bypass = true};
      internal::SetLightRead(false);
      return {};
    }

    // blur_y after blur_x was left out: left out where it reads and writes its noted views.
    if (runtime.left_out_frame == runtime.frame) {
      ComPtr<ID3D11Texture2D> result;
      {
        const std::shared_lock light_lock(light.mutex);
        if (!light.stale && std::ranges::equal(views, std::span(light.noted).last(views.size()))) {
          result = light.result;
        }
      }
      if (result) {
        const D3D11_BOX box = {.right = runtime.ao_view[0], .bottom = runtime.ao_view[1], .back = 1};
        native->CopySubresourceRegion(result.Get(), 0, 0, 0, 0, runtime.ao_target.Get(), 0, &box);
        internal::SetLightRead(true);
        return {.bypass = true};
      }
      // Its views changed after blur_x was left out: the game's blur_y over blur_x's last picture (a frame old) this frame,
      // learned again.
      if (!internal::blurs_changed_said.exchange(true)) {
        renodx::utils::log::w("[Total War] Ambient Occlusion: the game's AO blurs changed between blur_x and blur_y: learned again.");
      }
      const std::unique_lock light_lock(light.mutex);
      light.known = false;
      light.learned_frame = UINT64_MAX;
      return {};
    }

    // The game's blurs ran: blur_y reading the learned blur_x's target completes the chain; `result` made at the view
    // part's size and the AO target's format, and each view of blur_y's target given its clone (CloneLightView).
    const ComPtr<ID3D11Resource> blur_target = resource_of(target.Get());
    {
      const std::unique_lock light_lock(light.mutex);
      if (light.learned_frame != runtime.frame || handle(input.Get()) != light.blur_x_target || !blur_target) return {};
      std::ranges::copy(views, light.noted.begin() + views.size());
    }
    internal::TakeBackLightViews(false);
    ComPtr<ID3D11Texture2D> ao_texture;
    D3D11_TEXTURE2D_DESC ao_desc = {};
    if (SUCCEEDED(runtime.ao_target.As(&ao_texture))) {
      ao_texture->GetDesc(&ao_desc);
    }
    const D3D11_TEXTURE2D_DESC result_desc = {
        .Width = runtime.ao_view[0],
        .Height = runtime.ao_view[1],
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = ao_desc.Format,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE,
    };
    {
      const std::unique_lock light_lock(light.mutex);
      light.failure = S_OK;
      D3D11_TEXTURE2D_DESC made_desc = {};
      if (light.result) {
        light.result->GetDesc(&made_desc);
      }
      if (light.device != device || made_desc.Width != result_desc.Width || made_desc.Height != result_desc.Height
          || made_desc.Format != result_desc.Format) {
        light.result.Reset();
        if (ao_texture) {
          if (const HRESULT made = device->CreateTexture2D(&result_desc, nullptr, light.result.GetAddressOf()); FAILED(made)) {
            light.failure = made;
          }
        }
      }
      light.device = device;
      light.unusable = !light.result;
      light.blur_target = handle(blur_target.Get());
    }
    std::vector<uint64_t> blur_views;
    renodx::utils::resource::GetResourceInfo({handle(blur_target.Get())}, [&](const renodx::utils::resource::ResourceInfo& info) {
      blur_views.assign(info.resource_view_handles.begin(), info.resource_view_handles.end());
    });
    for (const uint64_t blur_view : blur_views) internal::CloneLightView({blur_view});
    const std::unique_lock light_lock(light.mutex);
    light.known = !light.unusable && !light.clones.empty();
    if (light.known) {
      if (internal::game_blur_frames.load(std::memory_order_relaxed) < internal::GAME_BLUR_FRAMES) internal::game_blur_frames = 0;
    } else if (++internal::game_blur_frames == internal::GAME_BLUR_FRAMES) {
      std::string why = "no view known";
      if (FAILED(light.failure)) {
        why = std::format("ours could not be made: 0x{:08X}", static_cast<uint32_t>(light.failure));
      } else if (light.unusable) {
        why = "a view has another clone";
      }
      renodx::utils::log::w(std::format("[Total War] Ambient Occlusion: the lights keep the game's blurred AO: {} of blur_y's target's views read ours ({}).",
                                        light.clones.size(), why));
    }
    return {};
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

#if defined(RENODX_TW_TRACED_GI_FORM)
// Whether this frame's AO pass has ours in its target (GT-VBAO's, or the rays' multiplied in after it; white where their trace is left to the sun draws).
inline bool OursThisFrame() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.ours_frame == internal::runtime.frame;
}

// Whether GT-VBAO is this frame's AO of the main view (drawn in the game's pass or at the sun draws, ao_at_sun.hpp). The lighting takes it
// as it takes the rays' AO [NV: RTXPT IntroSample.cpp:182-192: GTAO or RTAO; AORenderer.cpp:423: either into the G-buffer's AO;
// DeferredLightingCombine.hlsl:36, :65, :87, :135-137].
inline bool GtvbaoThisFrame() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.bitmask && internal::runtime.ours_frame == internal::runtime.frame;
}

// The shared march's open share in `picture` (its texture and its view; `view`: its part, from the corner on) is this frame's GT-VBAO of the
// main view (ao_at_sun.hpp; light_bounce.hpp TraceBefore): what BeginPass notes of a pass of its own.
inline void NoteOurs(ID3D11Texture2D* picture, ID3D11ShaderResourceView* picture_view, const std::array<UINT, 2>& view) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.ours_frame = runtime.frame;
  runtime.ao_target = picture;
  runtime.ao_picture = picture_view;
  runtime.ao_view = view;
}

// Whether this frame's AO pass of the main view was left white for it.
inline bool LeftWhite() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.white_frame == internal::runtime.frame;
}

// That AO before the game's blurs, a texel a render pixel from the corner on; null: none this frame. The game writes nothing else into
// its target before the frame's end (0 of 494 frame traces). The device from the context: the texture's GetDevice is ReShade's proxy,
// whose add-on events would run under this lock.
inline ComPtr<ID3D11ShaderResourceView> GtvbaoView(ID3D11DeviceContext* native) {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto& runtime = internal::runtime;
  ComPtr<ID3D11ShaderResourceView> view;
  if (!runtime.bitmask || runtime.ours_frame != runtime.frame || !runtime.ao_target) return view;
  if (runtime.ao_picture) return runtime.ao_picture;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (FAILED(device->CreateShaderResourceView(runtime.ao_target.Get(), nullptr, view.GetAddressOf()))) return {};
  return view;
}

#endif
// Every present: the visibility bitmask ambient occlusion on or off, its Temporal Smoothing, its resolution (`scale`: the
// game's size over its own, 1 full), Denoiser (the shaders read them from the settings too) and Sky Light Through
// Openings; returns the noise's coded frame for the shader (bitmask_ssao.hlsli AmbientNoise), d_ao_noise.md 3.1:
// - Ray Reconstruction at Full resolution: white noise, new in every pixel and frame (-1 - frame, repeating after 2^20),
//   raw and straight into the game's target, no filter and no history of ours whatever the rows say [NV: DLSS-RR
//   Integration Guide 3.5 Sampling and Noise, printed p21: inputs with minimal correlation spatially and temporally, white
//   noise or a high-quality hash, no sampling pattern shared across the screen; p22: RR "allows turning off other
//   denoising passes"] (NR11 W2: arm W).
// - Otherwise, Ray Reconstruction below Full included (NVIDIA's RTXPT keeps GTAO's filter and history there,
//   IntroSample.cpp:182-195; NR11 R2: N* SAME as N-L there): the 4 x 4 tile, its 6 turns (1 + frame % 6) while Temporal
//   Smoothing settles them, else still (0) [NV: RTXPT GTAOPass.hlsl:28, :86; XeGTAO turns its noise only "when TAA is
//   available", XeGTAO.h:149], the filter and the history as their rows say. The same for every anti-aliasing and upscaler.
// `bridge.reconstructing` alone, not NRD's (rt_core.hpp's nrd_ambient says NRD was asked for the rays' AO, and this one is
// drawn exactly where no rays were traced lately: dlaa_bridge.hpp AmbientDenoisedElsewhere is the rays' question).
// The shader's own test of the addon's target is the same (bitmask_ssao.hlsli): own_targets.
// `rays_alone`: the rays' AO stands alone in the game's target (not under Path-Traced Ambient), for the lights' read
// (OnOwnBlurDraw); it and `bitmask` off, that read's memory and views are let go.
inline float Update(bool bitmask, bool temporal, float scale, bool denoise, bool sky = false, bool rays_alone = false) {
  const bool reconstructing = dlaa_bridge::bridge.reconstructing;
  const std::unique_lock lock(internal::runtime.mutex);
  auto& runtime = internal::runtime;
  // The lights read the game's AO until this frame's blur_y says otherwise; the frame's AO target let go.
  internal::SetLightRead(false);
  runtime.ao_target.Reset();
  runtime.ao_picture.Reset();
  runtime.rays_alone = rays_alone;
  if (!bitmask && !rays_alone) {
    internal::TakeBackLightViews(true);
  }
  const bool had_targets = runtime.own_targets;
  const bool had_history = runtime.temporal;
  runtime.bitmask = bitmask;
#if defined(RENODX_TW_TRACED_GI_FORM)
  // From two marches to one: the main view's pictures let go (about 90 MB at 3/4 of 4K). Once: a small view's pass makes its own again.
  if (const bool shared = light_bounce::SharesMask(); std::exchange(runtime.shared, shared) != shared && shared) {
    runtime.objects.raw = {};
    runtime.objects.denoised = {};
    runtime.objects.history = {};
    internal::TakeBackLightViews(true);
  }
#endif
  runtime.scale = std::max(scale, 1.f);
  const bool white = bitmask && reconstructing && runtime.scale == 1.f;
  runtime.temporal = bitmask && temporal && !white;
  runtime.denoise = bitmask && denoise && !white;
  runtime.temporal_row = temporal;
  runtime.denoise_row = denoise;
  runtime.own_targets = bitmask && !white && (runtime.scale > 1.f || temporal || denoise);
  // Not drawn into from now on (Ray Reconstruction started at Full resolution, or the rows went off): their memory back (another
  // view's draw makes its own again).
  if (had_targets && !runtime.own_targets) {
    runtime.objects.raw = {};
    runtime.objects.denoised = {};
    runtime.objects.width = 0;
    runtime.objects.height = 0;
  }
  if (had_history && !runtime.temporal) {
    runtime.objects.history = {};
  }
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
    runtime.noise = static_cast<float>(1u + (runtime.frame % TILE_TURNS));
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
  bool blurred = false;
  for (const AmbientOcclusionDraw& draw : draws) {
    renodx::utils::command_action::Register(
        OnAmbientOcclusionDraw,
        {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW},
        &draw);
    for (const uint32_t blur : draw.blurs) {
      if (blur == 0u) continue;
      renodx::utils::command_action::Register(
          OnOwnBlurDraw, {.shader_hash = blur, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
      blurred = true;
    }
  }
  // The views of blur_y's target made later get theirs; a noted view gone is learned again (internal::LightRead).
  if (blurred) {
    reshade::register_event<reshade::addon_event::init_resource_view>(&internal::OnInitLightView);
    renodx::utils::resource::RegisterOnDestroyResourceViewInfoCallback(&internal::OnLightViewGone);
  }
  for (const light_bounce::SunDraw& draw : sun_draws) {
    if (!draw.standard) continue;
    renodx::utils::command_action::Register(
        OnSunDraw,
        {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW},
        &draw);
  }
}

#if defined(RENODX_TW_TRACED_GI_FORM)
// Behind rt_scene::Install, whose own hook of these passes must run before one that leaves them out.
inline void InstallShared(std::span<const AmbientOcclusionDraw> draws) {
  for (const AmbientOcclusionDraw& draw : draws) {
    renodx::utils::command_action::Register(
        OnSharedAmbientDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}
#endif

// The game's device is going away: the addon's objects on it with it (the depth levels' too).
inline void OnDestroyDevice(reshade::api::device* device) {
  depth_levels::OnDestroyDevice(device);
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  bool light_device = false;
  {
    const std::shared_lock light_lock(internal::light_read.mutex);
    light_device = internal::light_read.device.Get() == native;
  }
  if (light_device) {
    internal::TakeBackLightViews(true);
  }
  runtime.ao_target.Reset();
  runtime.ao_picture.Reset();
  if (runtime.objects.device.Get() != native) return;
  runtime.objects = {};
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(OnAmbientOcclusionDraw);
#if defined(RENODX_TW_TRACED_GI_FORM)
  renodx::utils::command_action::Unregister(OnSharedAmbientDraw);
#endif
  renodx::utils::command_action::Unregister(OnOwnBlurDraw);
  renodx::utils::command_action::Unregister(OnSunDraw);
  reshade::unregister_event<reshade::addon_event::init_resource_view>(&internal::OnInitLightView);
  renodx::utils::resource::UnregisterOnDestroyResourceViewInfoCallback(&internal::OnLightViewGone);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  internal::TakeBackLightViews(true);
  runtime.ao_target.Reset();
  runtime.ao_picture.Reset();
  runtime.objects = {};
}

}  // namespace twattila::ao_pass
