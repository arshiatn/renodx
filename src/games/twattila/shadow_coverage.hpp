/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <utility>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#include "./light_bounce.hpp"
#include "./pass_timing.hpp"
#include "./screen_space_shadows.hpp"

// Shadow coverage fallback (Attila 64, R-850 O3; a fix, no row): on a frame whose sun atlas got no draws (Sol's shadow
// refresh, or any rest that leaves the atlas and shadowmap_PS as the last drawn frame left them), the game's sun shaders
// still choose each pixel's level by today's view depth, and where today's pixel lies outside that level's old box they
// light it: holes while the camera moves. At the frame's first patched sun draw of the main view, after Bend's passes
// (screen_space_shadows' coverage_fallback), one compute pass (shadow_coverage.cs_5_0.hlsl: its comment cites MSCSM's
// map-based selection and how ours differs) reads the game's own camera_VS_PS, shadowmap_PS (cb1), atlas and comparison
// sampler as the draw binds them, the G-buffer's depth and Bend's mask, and writes the mask the sun draws read at t49 this
// frame: the failed levels' samples taken from the finest level that covers the pixel. Every other frame runs nothing. Off
// under Ray-Traced Shadows (no Bend mask there: screen_space_shadows is off) and with the game's MSAA. D3D11.
namespace twattila::shadow_coverage {

using Microsoft::WRL::ComPtr;

namespace internal {

// shadowmap_PS's slot in every shadowed sun shader of the game's read (B6DA03C5, C64DB947, 00D1F51E, 1B03A9FA, 23E4B7D8,
// 8D6F220D, 32539E8C; the atlas and its sampler move between t1-t8 and s0-s1, found by kind at the draw) and its registers.
constexpr UINT SHADOW_CONSTANTS_SLOT = 1;
constexpr UINT SHADOW_CONSTANTS_BYTES = 45 * 16;
constexpr UINT CAMERA_BYTES = 30 * 16;  // camera_VS_PS's c0-c29
constexpr UINT COUNTERS = 8;            // shadow_coverage.cs_5_0.hlsl's t_rw_counters

// shadow_coverage.cs_5_0.hlsl's shadow_coverage_settings.
struct ShaderSettings {
  std::array<uint32_t, 2> render_size = {};
  uint32_t trace = 0;
  uint32_t padding = 0;
};

struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11Buffer> settings;
  ShaderSettings uploaded = {};
  ComPtr<ID3D11Buffer> counters;
  ComPtr<ID3D11UnorderedAccessView> counters_uav;
  ComPtr<ID3D11Buffer> counters_read;  // staging: the one-frame trace's
  // The sun draws' t49 on a resting frame (Bend's mask's size and format).
  UINT width = 0;
  UINT height = 0;
  ComPtr<ID3D11UnorderedAccessView> mask_uav;
  ComPtr<ID3D11ShaderResourceView> mask_srv;
};

struct Runtime {
  std::shared_mutex mutex;
  bool enabled = false;
  uint64_t frame = 0;
  uint64_t computed_frame = UINT64_MAX;
  bool covered = false;       // this frame's t49 is ours (computed_frame)
  bool trace_wanted = false;  // a traced frame asked: counted at the next resting frame
  bool trace_read = false;    // counted: read at the next present
  uint64_t traced_frame = 0;
  DeviceObjects objects;
};

static Runtime runtime;
static bool installed = false;
// The atlas the main view's sun draws read (learned at the frame's first; 0: none yet) and whether it was bound as a depth
// target since the last present.
static std::atomic<uint64_t> atlas = 0;
static std::atomic_bool atlas_drawn = false;

}  // namespace internal

// Any draw target bind: the atlas bound as the depth target means the game draws into it this frame.
inline void OnBindTargets(reshade::api::command_list* cmd_list, uint32_t, const reshade::api::resource_view*,
                          reshade::api::resource_view dsv) {
  const uint64_t atlas = internal::atlas.load(std::memory_order_relaxed);
  if (dsv.handle == 0 || atlas == 0) return;
  if (cmd_list->get_device()->get_resource_from_view(dsv).handle == atlas) {
    internal::atlas_drawn.store(true, std::memory_order_relaxed);
  }
}

// A patched sun draw's occlusion (screen_space_shadows::SetCoverageFallback): on a resting frame Bend's `occlusion` with the
// failed levels' shadow put back, else null (`occlusion` as it is). `depth`: the draw's G-buffer depth channel.
inline ID3D11ShaderResourceView* Fallback(ID3D11DeviceContext* native, ID3D11ShaderResourceView* occlusion, const light_bounce::SunDraw& draw,
                                          ID3D11ShaderResourceView* depth) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  if (!runtime.enabled || occlusion == nullptr || depth == nullptr) return nullptr;
  if (runtime.computed_frame == runtime.frame) return runtime.covered ? objects.mask_srv.Get() : nullptr;
  runtime.computed_frame = runtime.frame;
  runtime.covered = false;
  if (frame_trace::Tracing()) {
    runtime.trace_wanted = true;
  }

  // The atlas: the square depth texture among the draw's views (rt_scene's rule for the per-frame map).
  std::array<ID3D11ShaderResourceView*, 16> views = {};
  native->PSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  ComPtr<ID3D11ShaderResourceView> atlas_view;
  uint64_t atlas = 0;
  for (auto* view : views) {
    if (view == nullptr) continue;
    ComPtr<ID3D11ShaderResourceView> owned;
    owned.Attach(view);
    ComPtr<ID3D11Resource> resource;
    owned->GetResource(resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(resource.As(&texture))) continue;
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    if (desc.Width == desc.Height && desc.Width >= 1024
        && (desc.Format == DXGI_FORMAT_R32_TYPELESS || desc.Format == DXGI_FORMAT_R24G8_TYPELESS || desc.Format == DXGI_FORMAT_R16_TYPELESS)) {
      atlas_view = owned;
      atlas = reinterpret_cast<uintptr_t>(resource.Get());
    }
  }
  // Resting: the atlas known from an earlier frame and not drawn into since the last present.
  const uint64_t known = internal::atlas.exchange(atlas, std::memory_order_relaxed);
  if (atlas == 0 || known != atlas || internal::atlas_drawn.load(std::memory_order_relaxed)) return nullptr;

  std::array<ID3D11SamplerState*, 16> samplers = {};
  native->PSGetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  ComPtr<ID3D11SamplerState> comparison;
  for (auto* sampler : samplers) {
    if (sampler == nullptr) continue;
    ComPtr<ID3D11SamplerState> owned;
    owned.Attach(sampler);
    D3D11_SAMPLER_DESC desc = {};
    owned->GetDesc(&desc);
    if (D3D11_DECODE_IS_COMPARISON_FILTER(desc.Filter)) {
      comparison = owned;
    }
  }
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> shadow;
  native->PSGetConstantBuffers(draw.camera_slot, 1, camera.GetAddressOf());
  native->PSGetConstantBuffers(internal::SHADOW_CONSTANTS_SLOT, 1, shadow.GetAddressOf());
  D3D11_BUFFER_DESC camera_desc = {};
  D3D11_BUFFER_DESC shadow_desc = {};
  if (camera) {
    camera->GetDesc(&camera_desc);
  }
  if (shadow) {
    shadow->GetDesc(&shadow_desc);
  }
  D3D11_SHADER_RESOURCE_VIEW_DESC depth_desc = {};
  depth->GetDesc(&depth_desc);
  ComPtr<ID3D11Resource> mask_resource;
  occlusion->GetResource(mask_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> mask_texture;
  if (!comparison || camera_desc.ByteWidth < internal::CAMERA_BYTES || shadow_desc.ByteWidth < internal::SHADOW_CONSTANTS_BYTES
      || depth_desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || FAILED(mask_resource.As(&mask_texture))) {
    return nullptr;
  }
  D3D11_TEXTURE2D_DESC mask_desc = {};
  mask_texture->GetDesc(&mask_desc);

  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (objects.device.Get() != device.Get()) {
    objects = {.device = device};
    const D3D11_BUFFER_DESC settings_desc = {.ByteWidth = sizeof(internal::ShaderSettings), .Usage = D3D11_USAGE_DEFAULT,
                                             .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_BUFFER_DESC counters_desc = {.ByteWidth = internal::COUNTERS * 4, .Usage = D3D11_USAGE_DEFAULT,
                                             .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                             .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    const D3D11_UNORDERED_ACCESS_VIEW_DESC counters_view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                            .Buffer = {.FirstElement = 0, .NumElements = internal::COUNTERS,
                                                                       .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    const D3D11_BUFFER_DESC read_desc = {.ByteWidth = internal::COUNTERS * 4, .Usage = D3D11_USAGE_STAGING,
                                         .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    const bool made = SUCCEEDED(device->CreateComputeShader(__shadow_coverage.data(), __shadow_coverage.size(), nullptr, objects.shader.GetAddressOf()))
                      && SUCCEEDED(device->CreateBuffer(&settings_desc, nullptr, objects.settings.GetAddressOf()))
                      && SUCCEEDED(device->CreateBuffer(&counters_desc, nullptr, objects.counters.GetAddressOf()))
                      && SUCCEEDED(device->CreateUnorderedAccessView(objects.counters.Get(), &counters_view, objects.counters_uav.GetAddressOf()))
                      && SUCCEEDED(device->CreateBuffer(&read_desc, nullptr, objects.counters_read.GetAddressOf()));
    if (!made) {
      renodx::utils::log::w("[Total War] Shadow coverage: could not create its shader or buffers.");
      objects = {.device = device};
    }
  }
  if (!objects.shader) return nullptr;
  if (objects.width != mask_desc.Width || objects.height != mask_desc.Height) {
    objects.width = 0;
    objects.mask_uav.Reset();
    objects.mask_srv.Reset();
    if (!screen_space_shadows::internal::MakeTexture(device.Get(), mask_desc.Width, mask_desc.Height, mask_desc.Format, &objects.mask_uav,
                                                     &objects.mask_srv)) {
      renodx::utils::log::w("[Total War] Shadow coverage: could not create its mask (", mask_desc.Width, " x ", mask_desc.Height, ").");
      return nullptr;
    }
    objects.width = mask_desc.Width;
    objects.height = mask_desc.Height;
  }

  const bool trace = runtime.trace_wanted && !runtime.trace_read;
  const auto render = frame_history::RenderSize(objects.width, objects.height);
  const internal::ShaderSettings settings = {.render_size = {render[0], render[1]}, .trace = (trace ? 1u : 0u)};
  if (std::memcmp(&settings, &objects.uploaded, sizeof(settings)) != 0) {
    native->UpdateSubresource(objects.settings.Get(), 0, nullptr, &settings, 0, 0);
    objects.uploaded = settings;
  }
  if (trace) {
    constexpr std::array<UINT, 4> ZEROS = {};
    native->ClearUnorderedAccessViewUint(objects.counters_uav.Get(), ZEROS.data());
  }
  // Ours is written below: not bound for the pixel shaders meanwhile (the last frame's draws left it at t49).
  ID3D11ShaderResourceView* no_view = nullptr;
  native->PSSetShaderResources(screen_space_shadows::internal::MASK_SLOT, 1, &no_view);
  {
    const screen_space_shadows::internal::ComputeState game_state(native);
    const pass_timing::OwnPass mark(native, "shadow_coverage", pass_timing::Stage::COMPUTE);
    screen_space_shadows::internal::ComputeState::Bind(native, objects.shader.Get(), {depth, occlusion, atlas_view.Get()},
                                                       {objects.mask_uav.Get(), trace ? objects.counters_uav.Get() : nullptr},
                                                       {camera.Get(), shadow.Get(), objects.settings.Get()});
    native->CSSetSamplers(0, 1, comparison.GetAddressOf());
    native->Dispatch((render[0] + 7) / 8, (render[1] + 7) / 8, 1);
  }
  if (trace) {
    native->CopyResource(objects.counters_read.Get(), objects.counters.Get());
    runtime.trace_wanted = false;
    runtime.trace_read = true;
    runtime.traced_frame = runtime.frame;
  }
  runtime.covered = true;
  return objects.mask_srv.Get();
}

// Every present: on or off (Attila 64, Bend's mask on, raster sun shadows, the bench's RENODX_TW_SHADOW_COVERAGE not 0), a
// new frame; a counted trace read (waits for the GPU, once) into ReShade.log and the traced frame's file. Off: its memory back.
inline void Update(bool enabled) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (runtime.trace_read && runtime.objects.counters_read) {
    ComPtr<ID3D11DeviceContext> context;
    runtime.objects.device->GetImmediateContext(context.GetAddressOf());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(runtime.objects.counters_read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      std::array<uint32_t, internal::COUNTERS> counts = {};
      std::memcpy(counts.data(), mapped.pData, sizeof(counts));
      context->Unmap(runtime.objects.counters_read.Get(), 0);
      const std::string line = std::format(
          "shadow coverage (O3), frame {}: failed samples by level {} {} {} {}; pixels with a failed level {}; changed {}; "
          "no level covering {}; game shadow 0 {}",
          runtime.traced_frame, counts[0], counts[1], counts[2], counts[3], counts[4], counts[5], counts[6], counts[7]);
      renodx::utils::log::i("[Total War] ", line);
      frame_trace::Mark(line);
    } else {
      renodx::utils::log::w("[Total War] Shadow coverage: its trace could not be read.");
    }
  }
  runtime.trace_read = false;
  runtime.enabled = enabled;
  ++runtime.frame;
  internal::atlas_drawn.store(false, std::memory_order_relaxed);
  if (!enabled) {
    runtime.objects = {};
    runtime.trace_wanted = false;
    internal::atlas.store(0, std::memory_order_relaxed);
  }
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::runtime.mutex);
  if (internal::runtime.objects.device.Get() == native) {
    internal::runtime.objects = {};
    internal::atlas.store(0, std::memory_order_relaxed);
  }
}

inline void Install() {
  internal::installed = true;
  reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnBindTargets);
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  screen_space_shadows::SetCoverageFallback(&Fallback);
}

inline void Uninstall() {
  if (!std::exchange(internal::installed, false)) return;
  screen_space_shadows::SetCoverageFallback(nullptr);
  reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnBindTargets);
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.objects = {};
  internal::atlas.store(0, std::memory_order_relaxed);
}

}  // namespace twattila::shadow_coverage
