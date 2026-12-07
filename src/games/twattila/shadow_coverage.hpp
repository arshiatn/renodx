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
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#include "./light_bounce.hpp"
#include "./pass_timing.hpp"
#include "./rt_scene.hpp"
#include "./screen_space_shadows.hpp"

// Shadow coverage fallback (Attila 64, R-850 O3; a fix, no row): on a frame whose sun atlas got no draws (Sol's shadow
// refresh, or any rest that leaves the atlas and shadowmap_PS as the last drawn frame left them), the game's sun shaders
// still choose each pixel's level by today's view depth, and where today's pixel lies outside that level's old box they
// light it: holes while the camera moves. At the frame's first patched sun draw of the main view, after Bend's passes
// (screen_space_shadows' coverage_fallback), one compute pass (shadow_coverage.cs_5_0.hlsl: its comment cites MSCSM's
// map-based selection and how ours differs) reads the game's own camera_VS_PS, shadowmap_PS (cb1), atlas and comparison
// sampler as the draw binds them, the G-buffer's depth and Bend's mask, and writes the mask the sun draws read at t49 this
// frame: the failed levels' samples taken from the finest level that covers the pixel. Every other frame runs nothing. With
// Screen-Space Shadows off it writes over no mask (t49 reads 0: t49' = 1 - D / G). Off under Ray-Traced Shadows and with
// the game's MSAA. D3D11.
namespace twattila::shadow_coverage {

using Microsoft::WRL::ComPtr;

namespace internal {

// shadowmap_PS: screen_space_shadows' SHADOW_CONSTANTS_SLOT / _BYTES, in the sun shaders whose RDEF has it there (its
// shadow_constants_hashes; every shadowed one of the 10 dumped; the atlas and its sampler move between t1-t8 and s0-s1,
// found by kind at the draw).
constexpr UINT CAMERA_BYTES = 30 * 16;  // camera_VS_PS's c0-c29
constexpr UINT COUNTERS = 8;            // shadow_coverage.cs_5_0.hlsl's t_rw_counters
// The one-frame trace counts the first frame at or after the request whose atlas was last drawn at least TRACE_AGE frames
// before it (age 1 is the frame right after a draw: its boxes match the camera but for one frame's move), and gives up
// after TRACE_WAIT frames (the atlas drawn every frame: no rest to count).
constexpr uint64_t TRACE_AGE = 2;
constexpr uint64_t TRACE_WAIT = 120;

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

// The traced frame's masks (the proof dump): Bend's (null: none, all 0) and ours, copied for the next present.
struct Dump {
  ComPtr<ID3D11Texture2D> input;
  ComPtr<ID3D11Texture2D> output;
};

struct Runtime {
  std::shared_mutex mutex;
  bool enabled = false;
  uint64_t frame = 0;
  // The atlas the main view's sun draws read (learned at the frame's first; 0: none yet) and the last frame it was bound
  // as a depth target in (OnBindTargets: under the shared lock, hence atomic). Resting: neither changed this frame.
  uint64_t atlas = 0;
  std::atomic<uint64_t> atlas_drawn_frame = 0;
  uint64_t computed_frame = UINT64_MAX;
  bool covered = false;       // this frame's t49 is ours (computed_frame)
  bool trace_wanted = false;  // a traced frame asked: counted at the first resting frame TRACE_AGE old
  uint64_t trace_asked_frame = 0;
  bool trace_read = false;    // counted: read at the next present
  uint64_t traced_frame = 0;
  uint64_t traced_atlas_drawn_frame = 0;
  std::unordered_set<uint32_t> unknown_hashes;  // sun shaders without shadowmap_PS at its slot (logged once each)
  bool two_bindings_logged = false;             // two atlases or comparison samplers bound (logged once)
  bool mask_failure_logged = false;             // the mask could not be made (logged once)
  Dump dump;
  DeviceObjects objects;
};

static Runtime runtime;
static bool installed = false;

}  // namespace internal

// Any draw target bind: the atlas bound as the depth target means the game draws into it this frame.
inline void OnBindTargets(reshade::api::command_list* cmd_list, uint32_t, const reshade::api::resource_view*,
                          reshade::api::resource_view dsv) {
  if (dsv.handle == 0) return;
  auto& runtime = internal::runtime;
  const std::shared_lock lock(runtime.mutex);
  if (rt_scene::DrawsInto(cmd_list, dsv, runtime.atlas)) {
    runtime.atlas_drawn_frame.store(runtime.frame, std::memory_order_relaxed);
  }
}

// A patched sun draw's occlusion (screen_space_shadows::SetCoverageFallback): on a resting frame Bend's `occlusion` (null:
// none, reads 0) with the failed levels' shadow put back, else null (`occlusion` as it is). `depth`: the draw's G-buffer depth
// channel, whose size Bend's mask has.
inline ID3D11ShaderResourceView* Fallback(ID3D11DeviceContext* native, ID3D11ShaderResourceView* occlusion, const light_bounce::SunDraw& draw,
                                          ID3D11ShaderResourceView* depth) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  if (!runtime.enabled || depth == nullptr) return nullptr;
  // Only a sun shader whose own constants are the ones the pass reads (the caller holds screen_space_shadows' lock).
  if (!screen_space_shadows::internal::runtime.shadow_constants_hashes.contains(draw.shader_hash)) {
    if (runtime.unknown_hashes.insert(draw.shader_hash).second) {
      renodx::utils::log::w("[Total War] Shadow coverage: sun shader ", std::format("0x{:08x}", draw.shader_hash), " has no shadowmap_PS of ",
                            screen_space_shadows::internal::SHADOW_CONSTANTS_BYTES, " bytes at cb",
                            screen_space_shadows::internal::SHADOW_CONSTANTS_SLOT, ": not covered.");
    }
    return nullptr;
  }
  if (runtime.computed_frame == runtime.frame) return runtime.covered ? objects.mask_srv.Get() : nullptr;
  runtime.computed_frame = runtime.frame;
  runtime.covered = false;
  if (frame_trace::Tracing() && !runtime.trace_wanted) {
    runtime.trace_wanted = true;
    runtime.trace_asked_frame = runtime.frame;
  }

  // The atlas: the sun's per-frame shadow map among the draw's views (rt_scene's rule).
  std::array<ID3D11ShaderResourceView*, 16> views = {};
  native->PSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  // One atlas only: the first match, none when another view is of a different one (a slot the shader does not declare
  // keeps whatever an earlier draw bound).
  ComPtr<ID3D11ShaderResourceView> atlas_view;
  uint64_t atlas = 0;
  bool one_atlas = true;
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
    if (!rt_scene::SunShadowMap(desc)) continue;
    const uint64_t handle = reinterpret_cast<uintptr_t>(resource.Get());
    if (atlas == 0) {
      atlas_view = owned;
      atlas = handle;
    } else if (handle != atlas) {
      one_atlas = false;
    }
  }
  // The same for the comparison sampler (two of the same state are one).
  std::array<ID3D11SamplerState*, 16> samplers = {};
  native->PSGetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  ComPtr<ID3D11SamplerState> comparison;
  D3D11_SAMPLER_DESC comparison_desc = {};
  bool one_comparison = true;
  for (auto* sampler : samplers) {
    if (sampler == nullptr) continue;
    ComPtr<ID3D11SamplerState> owned;
    owned.Attach(sampler);
    D3D11_SAMPLER_DESC desc = {};
    owned->GetDesc(&desc);
    if (!D3D11_DECODE_IS_COMPARISON_FILTER(desc.Filter)) continue;
    if (!comparison) {
      comparison = owned;
      comparison_desc = desc;
    } else if (std::memcmp(&desc, &comparison_desc, sizeof(desc)) != 0) {
      one_comparison = false;
    }
  }
  if (!one_atlas || !one_comparison) {
    if (!std::exchange(runtime.two_bindings_logged, true)) {
      renodx::utils::log::w("[Total War] Shadow coverage: the sun draw binds ", (one_atlas ? "two comparison samplers" : "two shadow atlases"),
                            ": not covered (said once).");
    }
    atlas = 0;
  }
  // Resting: the atlas known from an earlier frame and not drawn into this frame.
  const uint64_t known = std::exchange(runtime.atlas, atlas);
  const uint64_t drawn = runtime.atlas_drawn_frame.load(std::memory_order_relaxed);
  if (atlas == 0 || known != atlas || drawn == runtime.frame) return nullptr;

  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> shadow;
  native->PSGetConstantBuffers(draw.camera_slot, 1, camera.GetAddressOf());
  native->PSGetConstantBuffers(screen_space_shadows::internal::SHADOW_CONSTANTS_SLOT, 1, shadow.GetAddressOf());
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
  ComPtr<ID3D11Resource> depth_resource;
  depth->GetResource(depth_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> depth_texture;
  if (!comparison || camera_desc.ByteWidth < internal::CAMERA_BYTES || shadow_desc.ByteWidth < screen_space_shadows::internal::SHADOW_CONSTANTS_BYTES
      || depth_desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || FAILED(depth_resource.As(&depth_texture))) {
    return nullptr;
  }
  D3D11_TEXTURE2D_DESC mask_desc = {};
  depth_texture->GetDesc(&mask_desc);
  mask_desc.Format = DXGI_FORMAT_R8_UNORM;  // Bend's mask's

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
      if (!std::exchange(runtime.mask_failure_logged, true)) {
        renodx::utils::log::w("[Total War] Shadow coverage: could not create its mask (", mask_desc.Width, " x ", mask_desc.Height, ").");
      }
      return nullptr;
    }
    objects.width = mask_desc.Width;
    objects.height = mask_desc.Height;
  }

  const bool trace = runtime.trace_wanted && !runtime.trace_read && runtime.frame - drawn >= internal::TRACE_AGE;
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
    // The proof dump: this frame's input and output masks, read at the next present (one frame, nothing kept).
    runtime.traced_atlas_drawn_frame = drawn;
    const D3D11_TEXTURE2D_DESC staging_desc = {.Width = objects.width, .Height = objects.height, .MipLevels = 1, .ArraySize = 1,
                                               .Format = mask_desc.Format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING,
                                               .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Resource> output;
    objects.mask_srv->GetResource(output.GetAddressOf());
    ComPtr<ID3D11Resource> input;
    if (occlusion != nullptr) {
      occlusion->GetResource(input.GetAddressOf());
    }
    if ((!input || SUCCEEDED(device->CreateTexture2D(&staging_desc, nullptr, runtime.dump.input.GetAddressOf())))
        && SUCCEEDED(device->CreateTexture2D(&staging_desc, nullptr, runtime.dump.output.GetAddressOf()))) {
      if (input) {
        native->CopyResource(runtime.dump.input.Get(), input.Get());
      }
      native->CopyResource(runtime.dump.output.Get(), output.Get());
    } else {
      renodx::utils::log::w("[Total War] Shadow coverage: no staging for its proof dump.");
      runtime.dump = {};
    }
    runtime.trace_wanted = false;
    runtime.trace_read = true;
    runtime.traced_frame = runtime.frame;
  }
  runtime.covered = true;
  return objects.mask_srv.Get();
}

// Every present: on or off (Attila 64, raster sun shadows, the bench's RENODX_TW_SHADOW_COVERAGE not 0), a
// new frame; a counted trace read (waits for the GPU, once) into ReShade.log and the traced frame's file, or one line when
// TRACE_WAIT frames brought no atlas TRACE_AGE old. Off: its memory back.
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
      // The proof dump: in and out (R8, raw and 8-bit BMP) and where they differ (BMP, 255), by the frame trace's file.
      std::string dump_text = "no dump";
      if (runtime.dump.output) {
        D3D11_TEXTURE2D_DESC desc = {};
        runtime.dump.output->GetDesc(&desc);
        std::array<std::vector<uint8_t>, 3> images;  // in, out, diff
        bool read = true;
        for (size_t index = 0; index < 2; ++index) {
          images[index].resize(size_t{desc.Width} * desc.Height);
          ID3D11Texture2D* staging = (index == 0 ? runtime.dump.input : runtime.dump.output).Get();
          if (staging == nullptr) continue;
          D3D11_MAPPED_SUBRESOURCE texels = {};
          if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &texels))) {
            read = false;
            continue;
          }
          for (UINT y = 0; y < desc.Height; ++y) {
            std::memcpy(images[index].data() + (size_t{y} * desc.Width), static_cast<const uint8_t*>(texels.pData) + (size_t{y} * texels.RowPitch),
                        desc.Width);
          }
          context->Unmap(staging, 0);
        }
        if (read) {
          images[2].resize(images[0].size());
          size_t differing = 0;
          for (size_t at = 0; at < images[2].size(); ++at) {
            const bool differs = images[0][at] != images[1][at];
            images[2][at] = differs ? 255 : 0;
            differing += differs ? 1 : 0;
          }
          std::filesystem::path folder;
          {
            const std::lock_guard trace_lock(frame_trace::internal::state.mutex);
            folder = frame_trace::internal::state.folder;
          }
          // An 8-bit grey BMP: 14 + 40 header bytes, 256 palette entries, rows bottom up padded to 4 bytes.
          const uint32_t row_bytes = (desc.Width + 3u) & ~3u;
          const uint32_t pixel_offset = 14u + 40u + (256u * 4u);
          std::array<uint8_t, 14 + 40> header = {'B', 'M'};
          const auto put = [&header](size_t at, uint32_t value, size_t bytes) {
            for (size_t index = 0; index < bytes; ++index) {
              header[at + index] = static_cast<uint8_t>(value >> (8 * index));
            }
          };
          put(2, pixel_offset + (row_bytes * desc.Height), 4);
          put(10, pixel_offset, 4);
          put(14, 40, 4);
          put(18, desc.Width, 4);
          put(22, desc.Height, 4);
          put(26, 1, 2);
          put(28, 8, 2);
          put(46, 256, 4);
          std::array<uint8_t, 256 * 4> palette = {};
          for (uint32_t grey = 0; grey < 256; ++grey) {
            palette[(grey * 4) + 0] = palette[(grey * 4) + 1] = palette[(grey * 4) + 2] = static_cast<uint8_t>(grey);
          }
          const std::vector<uint8_t> padding(row_bytes - desc.Width, 0);
          const std::string stem = std::format("shadow_coverage_{}_{}x{}", runtime.traced_frame, desc.Width, desc.Height);
          bool written = true;
          for (size_t index = 0; index < images.size(); ++index) {
            constexpr std::array<const char*, 3> NAMES = {"in", "out", "diff"};
            if (index < 2) {
              std::ofstream raw(folder / std::format("{}_{}.raw", stem, NAMES[index]), std::ios::binary | std::ios::trunc);
              raw.write(reinterpret_cast<const char*>(images[index].data()), static_cast<std::streamsize>(images[index].size()));
              written = written && raw.good();
            }
            std::ofstream bmp(folder / std::format("{}_{}.bmp", stem, NAMES[index]), std::ios::binary | std::ios::trunc);
            bmp.write(reinterpret_cast<const char*>(header.data()), header.size());
            bmp.write(reinterpret_cast<const char*>(palette.data()), palette.size());
            for (UINT y = desc.Height; y-- > 0;) {
              bmp.write(reinterpret_cast<const char*>(images[index].data() + (size_t{y} * desc.Width)), desc.Width);
              bmp.write(reinterpret_cast<const char*>(padding.data()), static_cast<std::streamsize>(padding.size()));
            }
            written = written && bmp.good();
          }
          dump_text = std::format("dump {}{} ({} pixels differ)", stem, (written ? "_*" : " not written"), differing);
        } else {
          dump_text = "dump not read";
        }
      }
      runtime.dump = {};
      // The last three counts are among the pixels with a failed level (the pass counts no other pixel).
      const std::string line = std::format(
          "shadow coverage (O3), frame {} (asked at frame {}): atlas drawn at frame {}, {} frames old; failed samples by level "
          "{} {} {} {}; pixels with a failed level {}, of them changed {}, with no level covering {}, with game shadow 0 {}; {}",
          runtime.traced_frame, runtime.trace_asked_frame, runtime.traced_atlas_drawn_frame,
          runtime.traced_frame - runtime.traced_atlas_drawn_frame, counts[0], counts[1], counts[2], counts[3], counts[4], counts[5],
          counts[6], counts[7], dump_text);
      renodx::utils::log::i("[Total War] ", line);
      frame_trace::Mark(line);
    } else {
      renodx::utils::log::w("[Total War] Shadow coverage: its trace could not be read.");
    }
  }
  runtime.trace_read = false;
  if (runtime.trace_wanted && runtime.frame + 1 - runtime.trace_asked_frame >= internal::TRACE_WAIT) {
    const std::string line = std::format(
        "shadow coverage (O3), frame {} (asked at frame {}): no frame with an atlas {} or more frames old in {} frames; "
        "atlas drawn at frame {}; not counted",
        runtime.frame, runtime.trace_asked_frame, internal::TRACE_AGE, internal::TRACE_WAIT,
        runtime.atlas_drawn_frame.load(std::memory_order_relaxed));
    renodx::utils::log::i("[Total War] ", line);
    frame_trace::Mark(line);
    runtime.trace_wanted = false;
  }
  runtime.enabled = enabled;
  ++runtime.frame;
  if (!enabled) {
    runtime.objects = {};
    runtime.dump = {};
    runtime.trace_wanted = false;
    runtime.atlas = 0;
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
    internal::runtime.dump = {};
    internal::runtime.atlas = 0;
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
  internal::runtime.dump = {};
  internal::runtime.atlas = 0;
}

}  // namespace twattila::shadow_coverage
