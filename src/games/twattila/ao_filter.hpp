/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <type_traits>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./ask_again.hpp"
#include "./camera_cut.hpp"
#include "./compute_bindings.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_history.hpp"
#include "./light_bounce.hpp"
#include "./pass_timing.hpp"

// AO filter: the ambient occlusion's Temporal Smoothing and Denoiser for the games whose AO ao_pass.hpp does not draw
// (Troy, Pharaoh, Warhammer I-III: their own passes and line sweeps). Before the frame's first sun light draw of the main
// view, the AO texture the sun draws read (SunDraw::ao_slot) goes through ao_filter_resolve (the draw's G-buffer depth
// and camera, last frame's history and camera) and ao_filter_denoise into the addon's texture at the display's size,
// which the frame's sun draws read in its place. The game's compute bindings are put back after.
// With a TileAo (Shogun 2, whose shaders are ao_filter.hlsli's AO_FILTER_TILE builds): NVIDIA's order and forms [NV: RTXPT
// IntroSample/AORenderer.cpp:275-277], the denoise on the AO pass's own result at the AO's size, then the resolve, which adds the
// history and draws the sun draws' AO, and the same into the game's own target for its readers after them.
namespace twattila::ao_filter {

using Microsoft::WRL::ComPtr;

struct Settings {
  bool temporal = false;
  bool edge_fix = false;
  bool denoise = false;
};

// Each pixel's own motion this frame, for the resolve's AO_FILTER_GAME_MOTION build (null: not there).
struct GameMotion {
  ComPtr<ID3D11ShaderResourceView> velocity;  // the game's (rendered pixels, this frame minus last, y up)
  ComPtr<ID3D11ShaderResourceView> redrawn;   // object_motion.hpp's redraws (Targets::redrawn)
};

// The resolve's t4-t6: the game's velocity, its flags, the redraws. Without the velocity no flags either: they would say "own
// motion" where 0 is read.
inline std::array<ID3D11ShaderResourceView*, 3> MotionInputs(const GameMotion& motion, ID3D11ShaderResourceView* flags) {
  return {motion.velocity.Get(), (motion.velocity ? flags : nullptr), motion.redrawn.Get()};
}

// The AO pass's own result, drawn with GTAO's noise tile (twwarhammer2/bitmask_ao.hlsli AO_TILE_NOISE).
struct TileAo {
  // This frame's result and its distance from the camera, whose first texels are the view's; null: not drawn, or at another scale
  // (the Resolution row changed since the last Update).
  ComPtr<ID3D11ShaderResourceView> (*take)(float scale) = nullptr;
  float scale = 1.f;  // the 3D image's size over the AO's (1 or 2)
  // Null: only the camera's motion is known. Asked under this file's lock, at the frame's first sun draw: never back into it.
  GameMotion (*motion)() = nullptr;
};

namespace internal {

struct ShaderSettings {
  float width = 0.f;
  float height = 0.f;
  float inverse_width = 0.f;
  float inverse_height = 0.f;
  float history = 0.f;
  float edge_fix = 0.f;
  float denoise = 0.f;
  float scale = 1.f;
  float texture_inverse_width = 0.f;
  float texture_inverse_height = 0.f;
  float padding2[2] = {};
};

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

// Made on the game's device, again when it changes; the textures again when the display's size does.
struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  bool failed = false;
  ComPtr<ID3D11ComputeShader> resolve;
  ComPtr<ID3D11ComputeShader> resolve_msaa;
  ComPtr<ID3D11ComputeShader> denoise;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11Buffer> settings;
  ShaderSettings uploaded = {};
  ComPtr<ID3D11Buffer> camera;           // the sun draw's in Attila's layout
  ComPtr<ID3D11Buffer> previous_camera;  // last frame's (frame_history::KeepCamera)
  UINT width = 0;
  UINT height = 0;
  AskAgain again;
  std::array<UINT, 2> filtered_size = {};  // the 3D size of the last filtered frame
  std::array<Texture, 2> history;  // the result, its distance, frames (RGBA16F)
  size_t history_index = 0;        // this frame's
  Texture output;                  // the sun draws' AO (RGBA16F)
  // With a TileAo: the history holds the result and its distance at the AO's size (RG16F), as the filtered AO does.
  float scale = 0.f;  // the textures' (0: without)
  Texture filtered;
  // With a TileAo: the game's AO target and a view to write it.
  ComPtr<ID3D11Resource> game_target;
  ComPtr<ID3D11UnorderedAccessView> game_target_uav;
};

struct Runtime {
  std::shared_mutex mutex;
  Settings settings;
  TileAo tile;
  uint64_t frame = 0;
  UINT display_width = 0;
  UINT display_height = 0;
  uint64_t filtered_frame = UINT64_MAX;
  ComPtr<ID3D11ShaderResourceView> game_ao;  // this frame's (compared only; held to the next Update, so no other view gets its address)
  DeviceObjects objects;
};

static Runtime runtime;

inline bool Enabled() {
  return runtime.settings.temporal || runtime.settings.denoise;
}

// The shaders on `device`, the textures at `width` x `height`. Under the lock.
inline bool Prepare(ID3D11Device* device, UINT width, UINT height) {
  auto& objects = runtime.objects;
  if (objects.device.Get() != device) {
    objects = {};
    objects.device = device;
    const D3D11_SAMPLER_DESC sampler = {
        .Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT,
        .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
        .MaxLOD = D3D11_FLOAT32_MAX,
    };
    const D3D11_BUFFER_DESC settings = {.ByteWidth = sizeof(ShaderSettings), .Usage = D3D11_USAGE_DEFAULT,
                                        .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    objects.failed =
        FAILED(device->CreateComputeShader(__ao_filter_resolve.data(), __ao_filter_resolve.size(), nullptr, objects.resolve.GetAddressOf()))
        || FAILED(device->CreateComputeShader(__ao_filter_resolve_ms.data(), __ao_filter_resolve_ms.size(), nullptr,
                                              objects.resolve_msaa.GetAddressOf()))
        || FAILED(device->CreateComputeShader(__ao_filter_denoise.data(), __ao_filter_denoise.size(), nullptr, objects.denoise.GetAddressOf()))
        || FAILED(device->CreateSamplerState(&sampler, objects.sampler.GetAddressOf()))
        || FAILED(device->CreateBuffer(&settings, nullptr, objects.settings.GetAddressOf()));
    if (objects.failed) renodx::utils::log::w("[Total War] AO filter: could not create its shaders: off.");
  }
  if (objects.failed) return false;
  const bool tile = runtime.tile.take != nullptr;
  const float scale = (tile ? runtime.tile.scale : 0.f);
  // Ones that could not be made: at once at another size or on another device, else after a wait.
  if (objects.width == width && objects.height == height && objects.scale == scale) {
    if (objects.output.texture) return true;
    if (objects.again.Waits(runtime.frame)) return false;
  } else {
    objects.again = {};
  }
  objects.history = {};
  objects.output = {};
  objects.filtered = {};
  objects.width = width;
  objects.height = height;
  objects.scale = scale;
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
  };
  D3D11_TEXTURE2D_DESC ao_desc = desc;
  if (tile) {
    ao_desc.Width = static_cast<UINT>(std::ceil(static_cast<float>(width) / scale));
    ao_desc.Height = static_cast<UINT>(std::ceil(static_cast<float>(height) / scale));
    ao_desc.Format = DXGI_FORMAT_R16G16_FLOAT;
  }
  for (Texture* texture : {&objects.history[0], &objects.history[1], &objects.filtered, &objects.output}) {
    if (texture == &objects.filtered && !tile) continue;
    if (FAILED(device->CreateTexture2D((texture == &objects.output ? &desc : &ao_desc), nullptr, texture->texture.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(texture->texture.Get(), nullptr, texture->srv.GetAddressOf()))
        || FAILED(device->CreateUnorderedAccessView(texture->texture.Get(), nullptr, texture->uav.GetAddressOf()))) {
      if (objects.again.Failed(runtime.frame)) {
        renodx::utils::log::w("[Total War] AO filter: could not create its textures (", width, " x ", height, "): off until it can.");
      }
      objects.history = {};
      objects.output = {};
      objects.filtered = {};
      return false;
    }
  }
  objects.again = {};
  runtime.filtered_frame = UINT64_MAX;
  return true;
}

// This frame's filtered AO from the game's (`game_ao`), the G-buffer depth (`depth`; `msaa`: multisampled) and the
// camera in Attila's layout, `sun_mapping` (null: none) the sun draw's cb_ssao at b3; the compute stage's bindings put
// back after. Under the lock.
// `tile_ao`: the TileAo's (null: without). `motion`: MotionInputs' (nulls: none).
inline void Filter(ID3D11DeviceContext* native, ID3D11ShaderResourceView* game_ao, ID3D11ShaderResourceView* depth,
                   bool msaa, ID3D11Buffer* camera, ID3D11Buffer* sun_mapping, ID3D11ShaderResourceView* tile_ao = nullptr,
                   const std::array<ID3D11ShaderResourceView*, 3>& motion = {}) {
  auto& objects = runtime.objects;
  // Pass dump (test only): the inputs, the outputs before (and after) and the CPU state the replay sets.
  const pass_dump::Pass dump(native, "ao_filter.filter");
  pass_dump::Camera(native, camera);  // the camera line (every 30 presents while enabled), not only while a frame records
  if (pass_dump::Recording()) {
    pass_dump::Keep("ao_filter.settings_cpu", &runtime.settings, sizeof(runtime.settings));
    pass_dump::Value("ao_filter.frame", runtime.frame);
    pass_dump::Value("ao_filter.filtered_frame", runtime.filtered_frame);
    pass_dump::Value("ao_filter.history_index", objects.history_index);
    pass_dump::Value("ao_filter.filtered_width", objects.filtered_size[0]);
    pass_dump::Value("ao_filter.filtered_height", objects.filtered_size[1]);
    pass_dump::Value("ao_filter.msaa", msaa);
    pass_dump::Value("frame_history.render_width", frame_history::render_width.load());
    pass_dump::Value("frame_history.render_height", frame_history::render_height.load());
    pass_dump::Resource(native, "ao_filter.game_ao", game_ao);
    pass_dump::Resource(native, "ao_filter.depth", depth);
    pass_dump::Resource(native, "ao_filter.camera", camera);
    pass_dump::Resource(native, "ao_filter.previous_camera", objects.previous_camera.Get());
    pass_dump::Resource(native, "ao_filter.sun_mapping", sun_mapping);
    pass_dump::Resource(native, "ao_filter.history_0", objects.history[0].texture.Get());
    pass_dump::Resource(native, "ao_filter.history_1", objects.history[1].texture.Get());
    pass_dump::Resource(native, "ao_filter.output", objects.output.texture.Get());
    pass_dump::Resource(native, "ao_filter.tile_ao", tile_ao);
    pass_dump::Resource(native, "ao_filter.game_velocity", motion[0]);
    pass_dump::Resource(native, "ao_filter.game_flags", motion[1]);
    pass_dump::Resource(native, "ao_filter.redrawn_motion", motion[2]);
  }
  // Last frame's history only if it was made last frame at this 3D size (DLSS: the textures' top-left corner) and the
  // camera did not cut (camera_cut::frame_cut, told by anti_aliasing.hpp alone: Shogun 2 has none, there the distance test decides, as
  // in NVIDIA's, which has no reset at a cut).
  const auto size = frame_history::RenderSize(objects.width, objects.height);
  const bool history = runtime.settings.temporal && runtime.filtered_frame + 1 == runtime.frame && size == objects.filtered_size
                       && !camera_cut::frame_cut.load(std::memory_order_relaxed);
  const ShaderSettings settings = {
      .width = static_cast<float>(size[0]),
      .height = static_cast<float>(size[1]),
      .inverse_width = 1.f / static_cast<float>(size[0]),
      .inverse_height = 1.f / static_cast<float>(size[1]),
      .history = (history ? 1.f : 0.f),
      .edge_fix = (runtime.settings.edge_fix ? 1.f : 0.f),
      .denoise = (runtime.settings.denoise ? 1.f : 0.f),
      .scale = (tile_ao != nullptr ? objects.scale : 0.f),
      .texture_inverse_width = 1.f / static_cast<float>(objects.width),
      .texture_inverse_height = 1.f / static_cast<float>(objects.height),
  };
  // No-op in the game, where it is always true; in the replay nothing dispatched and nothing set yet.
  if (!pass_dump::Bytes("ao_filter.shader_settings", &settings, sizeof(settings))) return;
  objects.filtered_size = size;
  if (std::memcmp(&settings, &objects.uploaded, sizeof(ShaderSettings)) != 0) {
    native->UpdateSubresource(objects.settings.Get(), 0, nullptr, &settings, 0, 0);
    objects.uploaded = settings;
  }

  // A TileAo's target holds the pass's result as it was drawn: the filtered one goes there too (Shogun 2: 29 draws after the sun
  // light, decals, terrain tiles and rivers, and the reflections' resolve read it).
  if (tile_ao != nullptr) {
    ComPtr<ID3D11Resource> game_target;
    game_ao->GetResource(game_target.GetAddressOf());
    if (objects.game_target != game_target) {
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
      game_ao->GetDesc(&view_desc);
      const D3D11_UNORDERED_ACCESS_VIEW_DESC target_desc = {.Format = view_desc.Format, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
      objects.game_target = game_target;
      if (FAILED(objects.device->CreateUnorderedAccessView(game_target.Get(), &target_desc, objects.game_target_uav.ReleaseAndGetAddressOf()))) {
        renodx::utils::log::w("[Total War] AO filter: no view to write the game's AO target: its draws after the sun light keep the unfiltered AO.");
      }
    }
  }

  const ComputeBindings<7, 4, 3> game_bindings(native);
  if (sun_mapping != nullptr) {
    native->CSSetConstantBuffers(3, 1, &sun_mapping);
  }

  const UINT previous_index = objects.history_index;
  objects.history_index = 1 - objects.history_index;
  const std::array<ID3D11Buffer*, 3> constants = {camera, objects.previous_camera.Get(), objects.settings.Get()};
  native->CSSetConstantBuffers(0, 3, constants.data());
  native->CSSetSamplers(0, 1, objects.sampler.GetAddressOf());
  // Each pass a Time Each Pass line (`name`: its shader's), over `texels`.
  const auto pass = [&](const char* name, ID3D11ComputeShader* shader, const std::array<UINT, 2>& texels,
                        const std::array<ID3D11ShaderResourceView*, 7>& views, const std::array<ID3D11UnorderedAccessView*, 3>& outputs) {
    const pass_timing::OwnPass mark(native, name, pass_timing::Stage::COMPUTE);
    constexpr std::array<UINT, 3> KEEP_COUNTS = {UINT_MAX, UINT_MAX, UINT_MAX};
    constexpr std::array<ID3D11UnorderedAccessView*, 3> NO_UAVS = {};
    native->CSSetUnorderedAccessViews(0, 3, NO_UAVS.data(), KEEP_COUNTS.data());
    native->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    native->CSSetUnorderedAccessViews(0, 3, outputs.data(), KEEP_COUNTS.data());
    native->CSSetShader(shader, nullptr, 0);
    native->Dispatch((texels[0] + 7) / 8, (texels[1] + 7) / 8, 1);
  };
  const char* resolve_name = (msaa ? "ao_filter_resolve_ms" : "ao_filter_resolve");
  ID3D11ComputeShader* resolve = (msaa ? objects.resolve_msaa : objects.resolve).Get();
  auto* previous_history = objects.history[previous_index].srv.Get();
  const Texture& history_target = objects.history[objects.history_index];
  if (tile_ao != nullptr) {
    if (runtime.settings.denoise) {
      const std::array<UINT, 2> ao_size = {static_cast<UINT>(std::ceil(static_cast<float>(size[0]) / objects.scale)),
                                           static_cast<UINT>(std::ceil(static_cast<float>(size[1]) / objects.scale))};
      pass("ao_filter_denoise", objects.denoise.Get(), ao_size, {nullptr, nullptr, nullptr, tile_ao}, {objects.filtered.uav.Get(), nullptr});
    }
    pass(resolve_name, resolve, size,
         {nullptr, depth, previous_history, (runtime.settings.denoise ? objects.filtered.srv.Get() : tile_ao), motion[0], motion[1], motion[2]},
         {objects.output.uav.Get(), history_target.uav.Get(), objects.game_target_uav.Get()});
  } else {
    pass(resolve_name, resolve, size, {game_ao, depth, previous_history, nullptr}, {history_target.uav.Get(), nullptr});
    pass("ao_filter_denoise", objects.denoise.Get(), size, {game_ao, depth, history_target.srv.Get(), nullptr}, {objects.output.uav.Get(), nullptr});
  }
  frame_history::KeepCamera(objects.device.Get(), native, camera, std::addressof(objects.previous_camera));
}

}  // namespace internal

// A sun draw (the pass's light_bounce::SunDraw): at the frame's first of the main view its AO filtered; then each reads
// the addon's in place of the game's.
constexpr auto OnSunDraw = []<typename T, typename Context>(
                               Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
    if (!frame_history::MainViewport(native)) return {};
    auto& runtime = internal::runtime;
    const std::unique_lock lock(runtime.mutex);
    if (!internal::Enabled()) return {};
    const auto& sun_draw = command.template GetCallbackData<T>();
    if (sun_draw.ao_slot == UINT_MAX) return {};
    ComPtr<ID3D11ShaderResourceView> game_ao;
    native->PSGetShaderResources(sun_draw.ao_slot, 1, game_ao.GetAddressOf());
    if (!game_ao) return {};
    if (runtime.filtered_frame != runtime.frame) {
      // The main view's: its G-buffer depth at the display's size.
      ComPtr<ID3D11ShaderResourceView> depth;
      native->PSGetShaderResources(sun_draw.gbuffer_slot + 3, 1, depth.GetAddressOf());
      ComPtr<ID3D11Buffer> game_camera;
      native->PSGetConstantBuffers(sun_draw.camera_slot, 1, game_camera.GetAddressOf());
      if (!depth || !game_camera) return {};
      ComPtr<ID3D11Resource> depth_resource;
      depth->GetResource(depth_resource.GetAddressOf());
      ComPtr<ID3D11Texture2D> depth_texture;
      D3D11_TEXTURE2D_DESC depth_desc = {};
      if (FAILED(depth_resource.As(&depth_texture))) return {};
      depth_texture->GetDesc(&depth_desc);
      if (depth_desc.Width != runtime.display_width || depth_desc.Height != runtime.display_height) return {};
      ComPtr<ID3D11Device> device;
      native->GetDevice(device.GetAddressOf());
      ComPtr<ID3D11ShaderResourceView> tile_ao;
      if (runtime.tile.take != nullptr) {
        tile_ao = runtime.tile.take(runtime.tile.scale);
        if (!tile_ao) return {};
      }
      GameMotion motion;
      ComPtr<ID3D11ShaderResourceView> flags;  // the G-buffer's third
      if (runtime.tile.motion != nullptr) {
        motion = runtime.tile.motion();
        native->PSGetShaderResources(sun_draw.gbuffer_slot + 2, 1, flags.GetAddressOf());
      }
      if (!internal::Prepare(device.Get(), depth_desc.Width, depth_desc.Height)) return {};
      auto* camera = frame_history::AttilaCamera(device.Get(), native, game_camera.Get(), sun_draw.camera_layout,
                                                 std::addressof(runtime.objects.camera));
      ComPtr<ID3D11Buffer> sun_mapping;
      if (sun_draw.ssao_constants_slot != UINT_MAX) native->PSGetConstantBuffers(sun_draw.ssao_constants_slot, 1, sun_mapping.GetAddressOf());
      internal::Filter(native, game_ao.Get(), depth.Get(), depth_desc.SampleDesc.Count > 1, camera, sun_mapping.Get(), tile_ao.Get(),
                       MotionInputs(motion, flags.Get()));
      runtime.filtered_frame = runtime.frame;
      runtime.game_ao = game_ao;
    }
    if (game_ao == runtime.game_ao) {
      native->PSSetShaderResources(sun_draw.ao_slot, 1, runtime.objects.output.srv.GetAddressOf());
    }
    return {};
  }
};

// Every present: the settings and the main view's size (the display's). `tile`: the host's AO pass drawn for NVIDIA's filter.
inline void Update(reshade::api::swapchain* swapchain, const Settings& settings, const TileAo& tile = {}) {
  reshade::api::resource_desc display = {};
  if (settings.temporal || settings.denoise) {
    display = swapchain->get_device()->get_resource_desc(swapchain->get_current_back_buffer());
  }
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.settings = settings;
  internal::runtime.tile = tile;
  internal::runtime.game_ao.Reset();
  // Ray Reconstruction or NRD denoises it: the AO's own smoothing and denoiser leave its noise to them. [OURS-12: also
  // below Full under RR, today's rule (R-2310) until each port; NVIDIA's RTXPT keeps its filter there, as GT-VBAO's does
  // (ao_pass.hpp Update).] A TileAo's host asks that itself, with its noise.
  if (tile.take == nullptr && dlaa_bridge::AmbientDenoisedElsewhere()) {
    internal::runtime.settings.temporal = false;
    internal::runtime.settings.denoise = false;
  }
  // Off: its memory back (made again with its next pass).
  if (!internal::Enabled() && internal::runtime.objects.device) {
    internal::runtime.objects = {};
  }
  internal::runtime.display_width = display.texture.width;
  internal::runtime.display_height = display.texture.height;
  ++internal::runtime.frame;
}

// The game's sun draws (kept for as long as it is installed); those with an ao_slot are filtered.
inline void Install(std::span<const light_bounce::SunDraw> draws) {
  for (const auto& draw : draws) {
    if (draw.ao_slot == UINT_MAX) continue;
    renodx::utils::command_action::Register(
        OnSunDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW},
        &draw);
  }
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::runtime.mutex);
  if (internal::runtime.objects.device.Get() != native) return;
  internal::runtime.objects = {};
  internal::runtime.game_ao.Reset();
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(OnSunDraw);
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.objects = {};
  internal::runtime.game_ao.Reset();
}

}  // namespace twattila::ao_filter
