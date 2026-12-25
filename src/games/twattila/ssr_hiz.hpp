/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./anti_aliasing.hpp"
#include "./ask_again.hpp"
#include "./camera_cut.hpp"
#include "./compute_bindings.hpp"
#include "./frame_history.hpp"
#include "./pass_timing.hpp"

// The screen-space reflections' depth pyramid (ssr_hiz.hlsli's hierarchical march): on the game's reflection draw
// (ssr00 / ssr01, its replaced shaders' on_draw), once a frame, the depth it reads (t3, the scene's depth) copied into
// an R32 texture's first level and each further level the nearest of the one before (compute, the compute stage's
// bindings put back after), bound at the draw's t10 and unbound after it. With Reflection Rays Half / Quarter or the
// Reflection Denoiser: the draw also writes each pixel's hit (ssr_hiz.hlsli: its reflected distance and confidence) into
// a target the addon binds as its third, and after the draw ssr_resolve fills the pixels not traced this frame and
// blends the reflections with the last frame's (the reflected point reprojected), into the draw's target. D3D11.
// Under Ray Reconstruction (hit_distance_shader given): the draw writes the same hits, no resolve, and after it
// ssr_rr_hits makes its specular hit distance from them.
namespace twattila::ssr_hiz {

using Microsoft::WRL::ComPtr;

// The add-on's ssr_rr_hits.cs (Ray Reconstruction's specular hit distance from the march's hits); empty: none is made.
static std::span<const uint8_t> hit_distance_shader = {};
// The add-on's ssr_resolve_scene_pixel.cs (ResolveSettings::depth_size is set for it), before the device's objects are
// made; empty: ssr_resolve.cs.
static std::span<const uint8_t> resolve_shader = {};

namespace internal {

constexpr UINT DEPTH_SLOT = 3;   // the reflection shaders' gbuffer_channel_4_sampler: the scene's depth
constexpr UINT PYRAMID_SLOT = 10;
constexpr float HISTORY_WEIGHT = 0.85f;

// ssr_resolve.cs's ssr_resolve.
struct ResolveSettings {
  std::array<float, 2> size = {};
  std::array<float, 2> inverse_size = {};
  float denoise = 0.f;
  float reset = 1.f;
  float history_weight = 0.f;
  float from_eye = 0.f;  // 1: the cameras below
  std::array<float, 2> texture_inverse_size = {};
  std::array<float, 2> depth_size = {};  // the view's in the scene's depth, under a host's resolve_shader (else 0)
  std::array<float, 16> inverse_view_projection = {};   // this frame's rows as uploaded, inverted, from its eye
  std::array<float, 16> previous_view_projection = {};  // the last frame's as uploaded, from this frame's eye
};
static_assert(sizeof(ResolveSettings) == 11 * 16);

// ssr_rr_hits.cs's ssr_rr_hits.
struct HitDistanceSettings {
  uint32_t keep_rays = 0;
  std::array<uint32_t, 3> padding = {};
};

struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11ComputeShader> copy;
  ComPtr<ID3D11ComputeShader> reduce;
  // The depth's size: the pyramid (every level for the draw, each level alone for building it).
  UINT width = 0;
  UINT height = 0;
  AskAgain again;
  ComPtr<ID3D11ShaderResourceView> pyramid;
  std::vector<ComPtr<ID3D11ShaderResourceView>> level_views;
  std::vector<ComPtr<ID3D11UnorderedAccessView>> level_uavs;
  ComPtr<ID3D11ComputeShader> resolve;
  ComPtr<ID3D11Buffer> resolve_settings;
  ComPtr<ID3D11SamplerState> linear_clamp;
  ComPtr<ID3D11ComputeShader> hit_distance;
  ComPtr<ID3D11Buffer> hit_distance_settings;
  // The hit target, at the reflection target's size.
  UINT hit_width = 0;
  UINT hit_height = 0;
  AskAgain hit_again;
  ComPtr<ID3D11RenderTargetView> hit_rtv;
  ComPtr<ID3D11ShaderResourceView> hit_srv;
  // The reflection target's size and format: this frame's copy, the result, the histories (written this frame and the
  // last in turn) and the cameras (this frame's for the next, the last one's).
  UINT target_width = 0;
  UINT target_height = 0;
  DXGI_FORMAT target_format = DXGI_FORMAT_UNKNOWN;
  AskAgain target_again;
  ComPtr<ID3D11Texture2D> reflection_copy;
  ComPtr<ID3D11ShaderResourceView> reflection_copy_srv;
  ComPtr<ID3D11Texture2D> result;
  ComPtr<ID3D11UnorderedAccessView> result_uav;
  std::array<ComPtr<ID3D11Texture2D>, 2> histories;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> history_srvs;
  ComPtr<ID3D11Buffer> last_camera;
  ComPtr<ID3D11Buffer> previous_camera;
};

struct Runtime {
  std::shared_mutex mutex;
  bool enabled = false;
  bool denoise = false;
  int rays = 0;  // 0 every pixel, 1 half, 2 a quarter
  uint64_t frame = 0;
  uint64_t built_frame = UINT64_MAX;
  uint64_t cleared_frame = UINT64_MAX;
  uint64_t hit_distance_frame = UINT64_MAX;  // the last frame a draw's hits were asked for Ray Reconstruction
  uint64_t resolved_frame = UINT64_MAX;
  std::array<UINT, 2> resolved_size = {};  // the 3D image's in the depth then (below it under DLSS)
  size_t history_index = 0;  // the one written this frame
  bool history_valid = false;
  bool reset = true;
  // The resolve's cameras from this frame's eye (anti_aliasing.hpp HistoryCamerasNow): this frame, and the last frame they
  // were known at a resolve.
  bool from_eye = false;
  uint64_t eye_frame = UINT64_MAX;
  // The draw between OnReflectionDraw and OnReflectionDrawn: the slot its depth is read from, the game's view at the
  // pyramid's slot, and the game's targets while the hit target is bound with them (all put back after the draw).
  UINT depth_slot = DEPTH_SLOT;
  bool drawing = false;
  ComPtr<ID3D11ShaderResourceView> game_pyramid_slot_view;
  bool bound = false;
  bool resolves = false;      // the resolve after the draw
  bool hit_distance = false;  // Ray Reconstruction's hit distance after the draw
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
  ComPtr<ID3D11DepthStencilView> game_depth;
  DeviceObjects objects;
};

static Runtime runtime;

// The device's shaders, buffers and sampler; false: not available.
inline bool PrepareDevice(ID3D11Device* device) {
  auto& objects = runtime.objects;
  if (objects.device.Get() == device) return static_cast<bool>(objects.copy);
  objects = {};
  objects.device = device;
  const D3D11_BUFFER_DESC settings_desc = {.ByteWidth = sizeof(ResolveSettings), .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SAMPLER_DESC sampler_desc = {
      .Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT,
      .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
      .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
      .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
      .ComparisonFunc = D3D11_COMPARISON_NEVER,
      .MaxLOD = D3D11_FLOAT32_MAX,
  };
  const bool made =
      SUCCEEDED(device->CreateComputeShader(__ssr_hiz_copy.data(), __ssr_hiz_copy.size(), nullptr, objects.copy.GetAddressOf()))
      && SUCCEEDED(device->CreateComputeShader(__ssr_hiz_reduce.data(), __ssr_hiz_reduce.size(), nullptr,
                                               objects.reduce.GetAddressOf()))
      && SUCCEEDED(device->CreateComputeShader((resolve_shader.empty() ? __ssr_resolve.data() : resolve_shader.data()),
                                               (resolve_shader.empty() ? __ssr_resolve.size() : resolve_shader.size()), nullptr,
                                               objects.resolve.GetAddressOf()))
      && SUCCEEDED(device->CreateBuffer(&settings_desc, nullptr, objects.resolve_settings.GetAddressOf()))
      && SUCCEEDED(device->CreateSamplerState(&sampler_desc, objects.linear_clamp.GetAddressOf()));
  if (!made) {
    renodx::utils::log::w("[Total War] Reflections: could not create the depth pyramid's shaders.");
    objects = {};
    objects.device = device;
    return false;
  }
  if (!hit_distance_shader.empty()) {
    const D3D11_BUFFER_DESC hit_distance_desc = {.ByteWidth = sizeof(HitDistanceSettings), .Usage = D3D11_USAGE_DEFAULT,
                                                 .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device->CreateComputeShader(hit_distance_shader.data(), hit_distance_shader.size(), nullptr,
                                           objects.hit_distance.GetAddressOf()))
        || FAILED(device->CreateBuffer(&hit_distance_desc, nullptr, objects.hit_distance_settings.GetAddressOf()))) {
      renodx::utils::log::w("[Total War] Reflections: could not create the hit distance's shader: Ray Reconstruction takes "
                            "the screen-space reflections as infinitely far.");
      objects.hit_distance.Reset();
    }
  }
  return true;
}

// The pyramid for a `width` x `height` depth; false: not available.
inline bool Prepare(ID3D11Device* device, UINT width, UINT height) {
  auto& objects = runtime.objects;
  if (!PrepareDevice(device)) return false;
  // As the two below: what could not be made is asked for at once at another size or on another device, else after a wait.
  if (objects.width == width && objects.height == height) {
    if (objects.pyramid) return true;
    if (objects.again.Waits(runtime.frame)) return false;
  } else {
    objects.again = {};
  }
  objects.width = width;
  objects.height = height;
  objects.pyramid.Reset();
  objects.level_views.clear();
  objects.level_uavs.clear();
  UINT levels = 1;
  while ((std::max(width, height) >> levels) != 0) ++levels;
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = levels,
      .ArraySize = 1,
      .Format = DXGI_FORMAT_R32_FLOAT,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
  };
  ComPtr<ID3D11Texture2D> texture;
  bool made = SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
              && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, objects.pyramid.GetAddressOf()));
  for (UINT level = 0; made && level < levels; ++level) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
        .Format = DXGI_FORMAT_R32_FLOAT,
        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
        .Texture2D = {.MostDetailedMip = level, .MipLevels = 1},
    };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {
        .Format = DXGI_FORMAT_R32_FLOAT,
        .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D,
        .Texture2D = {.MipSlice = level},
    };
    made = SUCCEEDED(device->CreateShaderResourceView(texture.Get(), &view, objects.level_views.emplace_back().GetAddressOf()))
           && SUCCEEDED(device->CreateUnorderedAccessView(texture.Get(), &uav, objects.level_uavs.emplace_back().GetAddressOf()));
  }
  if (made) {
    objects.again = {};
  } else {
    if (objects.again.Failed(runtime.frame)) {
      renodx::utils::log::w("[Total War] Reflections: could not create the depth pyramid (", width, " x ", height, "): none until it can.");
    }
    objects.pyramid.Reset();
    objects.level_views.clear();
    objects.level_uavs.clear();
  }
  return made;
}

// This frame's pyramid from `depth_view`, the compute stage's bindings put back after.
inline void Build(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth_view) {
  auto& objects = runtime.objects;
  // Pass dump (test only): the depth and the pyramid before and after.
  const pass_dump::Pass dump(native, "ssr.build");
  if (pass_dump::Recording()) {
    pass_dump::Resource(native, "ssr.depth", depth_view);
    pass_dump::Resource(native, "ssr.pyramid", objects.pyramid.Get());
  }
  const ComputeBindings<1, 0> game_bindings(native);

  // The view off before the level is written, the written level bound before it is read.
  ID3D11ShaderResourceView* no_view = nullptr;
  for (size_t level = 0; level < objects.level_uavs.size(); ++level) {
    native->CSSetShaderResources(0, 1, &no_view);
    native->CSSetUnorderedAccessViews(0, 1, objects.level_uavs[level].GetAddressOf(), nullptr);
    if (level == 0) {
      native->CSSetShader(objects.copy.Get(), nullptr, 0);
      native->CSSetShaderResources(0, 1, &depth_view);
    } else {
      native->CSSetShader(objects.reduce.Get(), nullptr, 0);
      native->CSSetShaderResources(0, 1, objects.level_views[level - 1].GetAddressOf());
    }
    const UINT width = std::max(objects.width >> level, 1u);
    const UINT height = std::max(objects.height >> level, 1u);
    const pass_timing::OwnPass mark(native, (level == 0) ? "ssr_hiz_copy" : "ssr_hiz_reduce", pass_timing::Stage::COMPUTE);
    native->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
  }
}

// The hit target for a `width` x `height` reflection target; false: not available.
inline bool PrepareHit(ID3D11Device* device, UINT width, UINT height) {
  auto& objects = runtime.objects;
  if (objects.hit_width == width && objects.hit_height == height) {
    if (objects.hit_rtv) return true;
    if (objects.hit_again.Waits(runtime.frame)) return false;
  } else {
    objects.hit_again = {};
  }
  objects.hit_width = width;
  objects.hit_height = height;
  objects.hit_rtv.Reset();
  objects.hit_srv.Reset();
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = DXGI_FORMAT_R16G16_FLOAT,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
  };
  ComPtr<ID3D11Texture2D> hit;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, hit.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(hit.Get(), nullptr, objects.hit_srv.GetAddressOf()))
      || FAILED(device->CreateRenderTargetView(hit.Get(), nullptr, objects.hit_rtv.GetAddressOf()))) {
    if (objects.hit_again.Failed(runtime.frame)) {
      renodx::utils::log::w("[Total War] Reflections: could not create the hit target (", width, " x ", height, "): none until it can.");
    }
    objects.hit_rtv.Reset();
    objects.hit_srv.Reset();
    return false;
  }
  objects.hit_again = {};
  // Not drawn anywhere yet this frame: the new texture is cleared before its first draw.
  runtime.cleared_frame = UINT64_MAX;
  return true;
}

// The resolve's textures for the reflection target `desc` (its size and format); false: not available.
inline bool PrepareResolve(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& desc) {
  auto& objects = runtime.objects;
  if (!PrepareHit(device, desc.Width, desc.Height)) return false;
  if (objects.target_width == desc.Width && objects.target_height == desc.Height && objects.target_format == desc.Format) {
    if (objects.result) return true;
    if (objects.target_again.Waits(runtime.frame)) return false;
  } else {
    objects.target_again = {};
  }
  objects.target_width = desc.Width;
  objects.target_height = desc.Height;
  objects.target_format = desc.Format;
  const auto release = [&objects] {
    objects.reflection_copy.Reset();
    objects.reflection_copy_srv.Reset();
    objects.result.Reset();
    objects.result_uav.Reset();
    objects.histories = {};
    objects.history_srvs = {};
  };
  release();
  runtime.history_valid = false;
  const auto texture = [&](DXGI_FORMAT format, UINT bind, ComPtr<ID3D11Texture2D>* made) {
    const D3D11_TEXTURE2D_DESC texture_desc = {
        .Width = desc.Width,
        .Height = desc.Height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = format,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = bind,
    };
    return SUCCEEDED(device->CreateTexture2D(&texture_desc, nullptr, made->GetAddressOf()));
  };
  bool made = texture(desc.Format, D3D11_BIND_SHADER_RESOURCE, &objects.reflection_copy)
              && SUCCEEDED(device->CreateShaderResourceView(objects.reflection_copy.Get(), nullptr,
                                                            objects.reflection_copy_srv.GetAddressOf()))
              && texture(desc.Format, D3D11_BIND_UNORDERED_ACCESS, &objects.result)
              && SUCCEEDED(device->CreateUnorderedAccessView(objects.result.Get(), nullptr, objects.result_uav.GetAddressOf()));
  for (size_t index = 0; made && index < objects.histories.size(); ++index) {
    made = texture(desc.Format, D3D11_BIND_SHADER_RESOURCE, &objects.histories[index])
           && SUCCEEDED(device->CreateShaderResourceView(objects.histories[index].Get(), nullptr,
                                                         objects.history_srvs[index].GetAddressOf()));
  }
  if (made) {
    objects.target_again = {};
  } else {
    if (objects.target_again.Failed(runtime.frame)) {
      renodx::utils::log::w("[Total War] Reflections: could not create the resolve's textures (", desc.Width, " x ", desc.Height, ", format ",
                            static_cast<int>(desc.Format), "): none until it can.");
    }
    release();
  }
  return made;
}

// The reflection target `target` resolved (fill, denoiser) with the scene's depth and this frame's camera, the compute
// stage's bindings put back after.
inline void Resolve(ID3D11DeviceContext* native, ID3D11Resource* target, ID3D11ShaderResourceView* depth_view,
                    ID3D11Buffer* camera) {
  auto& objects = runtime.objects;
  // Pass dump (test only): the inputs, the outputs before (and after) and the CPU state the replay sets.
  const pass_dump::Pass dump(native, "ssr.resolve");
  pass_dump::Camera(native, camera);  // the camera line (every 30 presents while enabled), not only while a frame records
  if (pass_dump::Recording()) {
    pass_dump::Value("ssr.frame", runtime.frame);
    pass_dump::Value("ssr.resolved_frame", runtime.resolved_frame);
    pass_dump::Value("ssr.resolved_width", runtime.resolved_size[0]);
    pass_dump::Value("ssr.resolved_height", runtime.resolved_size[1]);
    pass_dump::Value("ssr.history_index", runtime.history_index);
    pass_dump::Value("ssr.history_valid", runtime.history_valid);
    pass_dump::Value("ssr.reset", runtime.reset);
    pass_dump::Value("ssr.from_eye", runtime.from_eye);
    pass_dump::Value("ssr.eye_frame", runtime.eye_frame);
    pass_dump::Value("ssr.denoise", runtime.denoise);
    pass_dump::Value("frame_history.render_width", frame_history::render_width.load());
    pass_dump::Value("frame_history.render_height", frame_history::render_height.load());
    pass_dump::Resource(native, "ssr.target", target);
    pass_dump::Resource(native, "ssr.depth", depth_view);
    pass_dump::Resource(native, "ssr.camera", camera);
    pass_dump::Resource(native, "ssr.hit", objects.hit_srv.Get());
    pass_dump::Resource(native, "ssr.reflection_copy", objects.reflection_copy.Get());
    pass_dump::Resource(native, "ssr.result", objects.result.Get());
    pass_dump::Resource(native, "ssr.history_0", objects.histories[0].Get());
    pass_dump::Resource(native, "ssr.history_1", objects.histories[1].Get());
    pass_dump::Resource(native, "ssr.last_camera", objects.last_camera.Get());
    pass_dump::Resource(native, "ssr.previous_camera", objects.previous_camera.Get());
  }
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  // The view's part of the target (DLSS below 100%: its top-left, the render size's share of the display, the scene
  // depth's size).
  std::array<UINT, 2> view = {objects.target_width, objects.target_height};
  std::array<UINT, 2> render_size = {};
  ComPtr<ID3D11Resource> depth_resource;
  depth_view->GetResource(depth_resource.GetAddressOf());
  if (ComPtr<ID3D11Texture2D> depth_texture; SUCCEEDED(depth_resource.As(&depth_texture))) {
    D3D11_TEXTURE2D_DESC depth_desc = {};
    depth_texture->GetDesc(&depth_desc);
    render_size = frame_history::RenderSize(depth_desc.Width, depth_desc.Height);
    view = {(objects.target_width * render_size[0] + depth_desc.Width - 1) / depth_desc.Width,
            (objects.target_height * render_size[1] + depth_desc.Height - 1) / depth_desc.Height};
  }
  const auto cameras = anti_aliasing::HistoryCamerasNow(camera).cameras;
  if (runtime.resolved_frame != runtime.frame) {
    // A new frame: the last one's camera becomes the previous one, the histories swap; after a gap, a camera cut
    // (camera_cut::frame_cut) or at another size of the 3D image (a point lies elsewhere in the same textures) the
    // history starts again.
    runtime.reset = !(runtime.history_valid && runtime.resolved_frame + 1 == runtime.frame && objects.last_camera)
                    || runtime.resolved_size != render_size || camera_cut::frame_cut.load(std::memory_order_relaxed);
    if (objects.last_camera) {
      frame_history::KeepCamera(device.Get(), native, objects.last_camera.Get(), std::addressof(objects.previous_camera));
    }
    runtime.history_index ^= 1;
    runtime.resolved_frame = runtime.frame;
    runtime.resolved_size = render_size;
    // From this frame's eye where the main view's cameras are known now (b0 one of their uploads this frame) and were at
    // the last frame's resolve: their last camera is then the last frame's, as the kept b1 is the last resolve's (else b0's
    // and the kept b1).
    runtime.from_eye = cameras && runtime.eye_frame + 1 == runtime.frame;
    if (cameras) {
      runtime.eye_frame = runtime.frame;
    }
  }
  {
    const pass_timing::OwnPass mark(native, "ssr_resolve_copy", pass_timing::Stage::NONE);
    native->CopyResource(objects.reflection_copy.Get(), target);
  }
  const bool from_eye = runtime.from_eye && cameras;
  ResolveSettings settings = {
      .size = {static_cast<float>(view[0]), static_cast<float>(view[1])},
      .inverse_size = {1.f / static_cast<float>(view[0]), 1.f / static_cast<float>(view[1])},
      .denoise = (runtime.denoise ? 1.f : 0.f),
      .reset = ((runtime.reset || !objects.previous_camera) ? 1.f : 0.f),
      .history_weight = HISTORY_WEIGHT,
      .from_eye = (from_eye ? 1.f : 0.f),
      .texture_inverse_size = {1.f / static_cast<float>(objects.target_width), 1.f / static_cast<float>(objects.target_height)},
  };
  if (!resolve_shader.empty()) {
    settings.depth_size = {static_cast<float>(render_size[0]), static_cast<float>(render_size[1])};
  }
  if (from_eye) {
    settings.inverse_view_projection = cameras->inverse_view_projection;
    settings.previous_view_projection = cameras->previous_uploaded;
  }
  // No-op in the game, where it is always true; in the replay the copy made and the frame's counters moved, no dispatch:
  // the mismatch is what it reports.
  if (!pass_dump::Bytes("ssr.resolve_settings", &settings, sizeof(settings))) return;
  native->UpdateSubresource(objects.resolve_settings.Get(), 0, nullptr, &settings, 0, 0);

  const std::array<ID3D11ShaderResourceView*, 4> views = {objects.reflection_copy_srv.Get(), objects.hit_srv.Get(), depth_view,
                                                          objects.history_srvs[runtime.history_index ^ 1].Get()};
  const std::array<ID3D11Buffer*, 3> constants = {camera, objects.previous_camera.Get(), objects.resolve_settings.Get()};
  constexpr std::array<ID3D11ShaderResourceView*, 4> NO_VIEWS = {};
  {
    const ComputeBindings<4, 3> game_bindings(native);
    const pass_timing::OwnPass mark(native, "ssr_resolve", pass_timing::Stage::COMPUTE);
    native->CSSetShader(objects.resolve.Get(), nullptr, 0);
    native->CSSetShaderResources(0, 4, NO_VIEWS.data());
    native->CSSetUnorderedAccessViews(0, 1, objects.result_uav.GetAddressOf(), nullptr);
    native->CSSetShaderResources(0, 4, views.data());
    native->CSSetConstantBuffers(0, 3, constants.data());
    native->CSSetSamplers(0, 1, objects.linear_clamp.GetAddressOf());
    native->Dispatch((objects.target_width + 7) / 8, (objects.target_height + 7) / 8, 1);
  }
  {
    const pass_timing::OwnPass mark(native, "ssr_resolve_copy_back", pass_timing::Stage::NONE);
    native->CopyResource(target, objects.result.Get());
    native->CopyResource(objects.histories[runtime.history_index].Get(), objects.result.Get());
  }
  frame_history::KeepCamera(device.Get(), native, camera, std::addressof(objects.last_camera));
  runtime.history_valid = true;
}

inline ID3D11DeviceContext* ImmediateContext(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return nullptr;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return nullptr;
  return native;
}

}  // namespace internal

// Before the game's reflection draw (the depth it reads at `depth_slot`): this frame's pyramid (once) at its t10; with it
// off, none (the game's march). With the resolve, or `hit_distance` (Ray Reconstruction runs and OnReflectionDrawn gets
// its target; either march): the hit target (cleared once a frame) bound as the third target. `march` false: no pixel of
// the draw marches (ray-traced reflections on all of them), neither.
inline bool OnReflectionDraw(reshade::api::command_list* cmd_list, UINT depth_slot = internal::DEPTH_SLOT, bool march = true,
                             bool hit_distance = false) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto* native = internal::ImmediateContext(cmd_list);
  if (native == nullptr) return true;
  ID3D11ShaderResourceView* pyramid = nullptr;
  if (runtime.enabled && march) {
    ComPtr<ID3D11ShaderResourceView> depth_view;
    native->PSGetShaderResources(depth_slot, 1, depth_view.GetAddressOf());
    D3D11_SHADER_RESOURCE_VIEW_DESC depth_desc = {};
    ComPtr<ID3D11Resource> resource;
    ComPtr<ID3D11Texture2D> texture;
    D3D11_TEXTURE2D_DESC texture_desc = {};
    if (depth_view) {
      depth_view->GetDesc(&depth_desc);
      depth_view->GetResource(resource.GetAddressOf());
    }
    if (resource && SUCCEEDED(resource.As(&texture))) texture->GetDesc(&texture_desc);
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    if (depth_desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D && texture_desc.Width != 0
        && internal::Prepare(device.Get(), texture_desc.Width, texture_desc.Height)) {
      if (runtime.built_frame != runtime.frame) {
        internal::Build(native, depth_view.Get());
        runtime.built_frame = runtime.frame;
      }
      pyramid = runtime.objects.pyramid.Get();
    }
  }
  native->PSGetShaderResources(internal::PYRAMID_SLOT, 1, runtime.game_pyramid_slot_view.ReleaseAndGetAddressOf());
  native->PSSetShaderResources(internal::PYRAMID_SLOT, 1, &pyramid);
  runtime.depth_slot = depth_slot;
  runtime.drawing = true;
  runtime.bound = false;
  runtime.resolves = pyramid != nullptr && (runtime.denoise || runtime.rays != 0);
  runtime.hit_distance = false;
  if (hit_distance && march) {
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    runtime.hit_distance = internal::PrepareDevice(device.Get()) && runtime.objects.hit_distance;
    runtime.hit_distance_frame = runtime.frame;
  }
  if (runtime.resolves || runtime.hit_distance) {
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
    native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), runtime.game_depth.ReleaseAndGetAddressOf());
    for (size_t index = 0; index < targets.size(); ++index) runtime.game_targets[index].Attach(targets[index]);
    ComPtr<ID3D11Resource> resource;
    ComPtr<ID3D11Texture2D> texture;
    D3D11_TEXTURE2D_DESC desc = {};
    if (targets[0] != nullptr) targets[0]->GetResource(resource.GetAddressOf());
    if (resource && SUCCEEDED(resource.As(&texture))) texture->GetDesc(&desc);
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    if (desc.Width != 0 && desc.SampleDesc.Count == 1
        && (runtime.resolves ? internal::PrepareResolve(device.Get(), desc)
                             : internal::PrepareHit(device.Get(), desc.Width, desc.Height))) {
      if (runtime.cleared_frame != runtime.frame) {
        constexpr FLOAT NOT_DRAWN[4] = {0.f, -2.f, 0.f, 0.f};
        const pass_timing::OwnPass mark(native, "ssr_hit_clear", pass_timing::Stage::NONE);
        native->ClearRenderTargetView(runtime.objects.hit_rtv.Get(), NOT_DRAWN);
        runtime.cleared_frame = runtime.frame;
      }
      const std::array<ID3D11RenderTargetView*, 3> bound = {targets[0], targets[1], runtime.objects.hit_rtv.Get()};
      native->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), runtime.game_depth.Get());
      runtime.bound = true;
    } else {
      runtime.game_targets = {};
      runtime.game_depth.Reset();
    }
  }
  return true;
}

// Between the two: whether this draw's hits are Ray Reconstruction's too (OnReflectionDrawn writes them).
inline bool HitsAsked() {
  const std::unique_lock lock(internal::runtime.mutex);
  return internal::runtime.drawing && internal::runtime.bound && internal::runtime.hit_distance;
}

// After it: the game's view back in the pyramid's place (which is written again next frame); with the hit target, the
// game's targets back, the resolve, and Ray Reconstruction's hit distance into `hit_distance_target` (R16F, the display's
// size, its top-left render size; `keep_rays`: it holds the ray-traced reflections' distances of this frame, kept where
// the march drew nothing; else those get a distance by Ray Reconstruction's `roughness` guide, null: smooth). True: it was written.
inline bool OnReflectionDrawn(reshade::api::command_list* cmd_list, ID3D11UnorderedAccessView* hit_distance_target = nullptr,
                              bool keep_rays = false, ID3D11ShaderResourceView* roughness = nullptr) {
  auto* native = internal::ImmediateContext(cmd_list);
  if (native == nullptr) return false;
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (!runtime.drawing) return false;
  runtime.drawing = false;
  native->PSSetShaderResources(internal::PYRAMID_SLOT, 1, runtime.game_pyramid_slot_view.GetAddressOf());
  runtime.game_pyramid_slot_view.Reset();
  if (!runtime.bound) return false;
  runtime.bound = false;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  for (size_t index = 0; index < targets.size(); ++index) targets[index] = runtime.game_targets[index].Get();
  native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), runtime.game_depth.Get());
  ComPtr<ID3D11ShaderResourceView> depth_view;
  native->PSGetShaderResources(runtime.depth_slot, 1, depth_view.GetAddressOf());
  ComPtr<ID3D11Buffer> camera;
  native->PSGetConstantBuffers(0, 1, camera.GetAddressOf());
  ComPtr<ID3D11Resource> target;
  runtime.game_targets[0]->GetResource(target.GetAddressOf());
  if (depth_view && camera && runtime.resolves) {
    internal::Resolve(native, target.Get(), depth_view.Get(), camera.Get());
  }
  runtime.game_targets = {};
  runtime.game_depth.Reset();
  if (!runtime.hit_distance || hit_distance_target == nullptr || !depth_view || !camera) return false;
  // The pass's own inputs, still bound: its normals (t0), its stencil (t8) and its parameters (b2).
  ComPtr<ID3D11ShaderResourceView> normals;
  native->PSGetShaderResources(0, 1, normals.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> stencil;
  native->PSGetShaderResources(8, 1, stencil.GetAddressOf());
  ComPtr<ID3D11Buffer> parameters;
  native->PSGetConstantBuffers(2, 1, parameters.GetAddressOf());
  if (!normals || !stencil || !parameters) return false;
  auto& objects = runtime.objects;
  const internal::HitDistanceSettings settings = {.keep_rays = (keep_rays ? 1u : 0u)};
  native->UpdateSubresource(objects.hit_distance_settings.Get(), 0, nullptr, &settings, 0, 0);
  D3D11_TEXTURE2D_DESC target_desc = {};
  ComPtr<ID3D11Resource> resource;
  hit_distance_target->GetResource(resource.GetAddressOf());
  if (ComPtr<ID3D11Texture2D> texture; SUCCEEDED(resource.As(&texture))) texture->GetDesc(&target_desc);
  const std::array<ID3D11ShaderResourceView*, 5> views = {objects.hit_srv.Get(), depth_view.Get(), normals.Get(), stencil.Get(), roughness};
  const std::array<ID3D11Buffer*, 3> constants = {camera.Get(), parameters.Get(), objects.hit_distance_settings.Get()};
  constexpr std::array<ID3D11ShaderResourceView*, 5> NO_VIEWS = {};
  const ComputeBindings<5, 3> game_bindings(native);
  const pass_timing::OwnPass mark(native, "ssr_rr_hits", pass_timing::Stage::COMPUTE);
  native->CSSetShader(objects.hit_distance.Get(), nullptr, 0);
  native->CSSetShaderResources(0, 5, NO_VIEWS.data());
  native->CSSetUnorderedAccessViews(0, 1, &hit_distance_target, nullptr);
  native->CSSetShaderResources(0, 5, views.data());
  native->CSSetConstantBuffers(0, 3, constants.data());
  native->Dispatch((target_desc.Width + 7) / 8, (target_desc.Height + 7) / 8, 1);
  return true;
}

// Every present: the settings (`rays`: 0 every pixel, 1 half, 2 a quarter), a new frame.
inline void Update(bool enabled, bool denoise, int rays) {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.enabled = enabled;
  internal::runtime.denoise = denoise;
  internal::runtime.rays = rays;
  // Off: its memory back (made again at the next reflection draw), but while Ray Reconstruction takes the game's march's
  // hits.
  if (!enabled && internal::runtime.objects.device && internal::runtime.hit_distance_frame != internal::runtime.frame) {
    internal::runtime.objects = {};
  }
  ++internal::runtime.frame;
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::runtime.mutex);
  auto& runtime = internal::runtime;
  ComPtr<ID3D11Device> held_device = runtime.objects.device;
  if (!held_device) {
    // With the march off no objects: what a draw without its OnReflectionDrawn still holds names the device.
    ID3D11DeviceChild* held = runtime.game_pyramid_slot_view.Get();
    if (held == nullptr) {
      held = runtime.game_targets[0].Get();
    }
    if (held != nullptr) {
      held->GetDevice(held_device.GetAddressOf());
    }
  }
  if (held_device.Get() != native) return;
  runtime.objects = {};
  // A draw whose OnReflectionDrawn never came: what it held of the game's.
  runtime.drawing = false;
  runtime.bound = false;
  runtime.game_pyramid_slot_view.Reset();
  runtime.game_targets = {};
  runtime.game_depth.Reset();
}

}  // namespace twattila::ssr_hiz
