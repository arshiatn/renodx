/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <type_traits>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./apply_rounding.hpp"
#include "./device_end.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_history.hpp"
#include "./light_bounce.h"
#include "./pass_timing.hpp"

// Light Bounce (Experimental): screen-space indirect light with the game's deferred sun light draws (each lighting
// model draws its own pixels, by stencil), their camera and G-buffer, bound again at the addon's own slots (t42-t45,
// b11) for its shaders. After the frame's first standard draw (most of the screen lit by then), at full, half, quarter
// or eighth resolution with the addon's full-screen triangle: a copy of the light buffer (t40; with the game's MSAA its
// resolve), the prepare pass
// (light_bounce_prepare: light, position and normal per texel, t46-t47; with Multi-Bounce the last trace's output at
// t41 too) and its levels at 1/2 to 1/32 of that
// (light_bounce_levels: the trace's far samples read them, in the texture cache), then the trace (light_bounce_trace)
// into the raw target (light_bounce_trace, the history at t41 for Checkerboard), the resolve (light_bounce_resolve: this
// frame and the last frames' bounce held within the frame's neighbourhood) into one of two history textures, reading
// the other (t41) and the last frame's camera (b10, a copy made after each trace), and with the Denoiser
// (light_bounce_denoise: 16 taps along the surface) into the denoised target the apply then reads.
// After every sun draw: the apply (light_bounce_apply), that draw again (its vertices, depth / stencil: its pixels),
// added to the light buffer; draws before the trace take the last frame's. Everything it binds is put back after.
// Directional Light Bounce (Sliders::directional; its shader code in Attila's *_sh builds of the passes, internal::Passes,
// light_bounce.h): the screen-space trace, the resolve and the denoiser write each texel's (g, w) and zonal amplitude
// beside their bounce (ShTargets), the next pass and the apply read them at t56-t59.
// With the game's MSAA (its *_ms sun light draws: a multisampled light buffer and G-buffer) the prepare and the apply are
// their *_ms builds (light_bounce_gbuffer.hlsli: the prepare reads sample 0, the apply each sample, or with the Fast
// MSAA setting once per pixel at sample 0: its *_ms_pixel build). D3D11, the main
// view (the display's size). Every Total War game with the Light Bounce, each with its own light_bounce_*.hlsl wrappers
// of these shaders (its G-buffer's decode: light_bounce.hlsli).
namespace twattila::light_bounce {

using Microsoft::WRL::ComPtr;

// SunDraw::ambient_final_sites' Warhammer II form (screen_space_shadows::PatchAmbient): one place, after the spherical
// harmonics' if (on lighting_VS_PS c11.y). _Z: Warhammer's, the if on c11.z.
constexpr uint32_t AMBIENT_AFTER_HARMONICS = UINT32_MAX;
constexpr uint32_t AMBIENT_AFTER_HARMONICS_Z = UINT32_MAX - 1;

// One of the game's sun light draws: its pixel shader, whether it is the standard lighting model's (the trace follows
// the frame's first), its G-buffer's first slot (normal, colour, constants, depth: 4), its camera's, its lighting_VS_PS'
// and sun_direction's first float there (the screen-space shadows'), its camera's layout when not Attila's (for the
// screen-space shadows and ao_filter.hpp; the Light Bounce's shaders declare each game's own), and its ambient
// occlusion texture's slot (ao_filter.hpp; none: UINT_MAX).
struct SunDraw {
  uint32_t shader_hash = 0u;
  bool standard = false;
  UINT gbuffer_slot = 0;
  UINT camera_slot = 0;
  UINT lighting_slot = 2;
  UINT sun_direction = 1;  // c0.y
  std::span<const frame_history::CameraRun> camera_layout = {};
  UINT ao_slot = UINT_MAX;
  // Warhammer III: its cb_ssao, whose two overscans say where the AO texture holds a pixel (UINT_MAX: where it is on screen).
  UINT ssao_constants_slot = UINT_MAX;
  // How many places its final ambient is made in (screen_space_shadows::PatchAmbient; 0: the first cube read, Attila's;
  // AMBIENT_AFTER_HARMONICS: Warhammer II's one place; AMBIENT_AFTER_HARMONICS_Z: Warhammer's).
  uint32_t ambient_final_sites = 0;
  // For its light_bounce.hlsli's BounceDiffuseAlbedo, where a game's sun shaders differ.
  float diffuse_rule = 0.f;
  // Warhammer III: its t_world_spherical_harmonics, for the sky rt_sun builds (UINT_MAX: rt_sun reads no texture).
  UINT sky_harmonics_slot = UINT_MAX;
  // Warhammer III: the slot of its environment_PS constants, its t_specular_array and its sampler (the same in its sun
  // shaders), for the sky rt_sun builds as the game's light probes see it (UINT_MAX: none).
  UINT environment_slot = UINT_MAX;
  // D5's allow-list (d_f16_audit_1212 4): the apply's sum to nearest on an R11G11B10F light's grid at this draw. Only for
  // a draw Q6's census showed non-indexed, at most 2 triangles and over the whole viewport (a pixel drawn twice would find
  // the first's sum), once B5-c's identity passed for it. B5-c has no MSAA leg: a draw kind under the game's MSAA stays
  // unlisted until one exists. Empty until then.
  bool round_apply = false;
};

// The Light Bounce sliders, as the addon's settings hold them (strength 0: off).
struct Sliders {
  float strength = 0.f;
  float radius = 3.f;      // metres
  float thickness = 0.15f;  // metres, the ambient occlusion's
  float quality = 0.f;     // 8 x 2^this samples per side of a direction (0-2)
  float directions = 1.f;  // 2^this directions (0-4)
  float resolution = 1.f;  // the trace at 1 / 2^this of the resolution (0-3)
  float temporal = 1.f;    // 1: the last frames' bounce kept (with the noise moving every frame)
  float msaa_pixel = 0.f;  // 1: with the game's MSAA the apply once per pixel (else each sample)
  float multi_bounce = 0.f;  // 0-1: the share of the last frame's bounce that bounces again (0: one bounce)
  float checkerboard = 0.f;  // 1: with temporal, half the texels traced each frame
  float backface = 0.f;        // 1: light from a surface's back side rejected
  float auto_thickness = 0.f;  // 1: each occluder as thick as it is wide
  float denoise = 0.f;         // 1: the resolved bounce smoothed along surfaces before the apply
  float directional = 0.f;     // 1: Directional Light Bounce (the screen-space trace's; light_bounce.h)
};

namespace internal {

// The passes Directional Light Bounce changes, as embed/shaders.h holds them: their own builds, and with it on their
// _sh entries' (each defines LIGHT_BOUNCE_DIRECTIONAL first, light_bounce.h). Attila's alone: every other add-on's passes
// stay without its code, and it stays off there.
struct Passes {
  std::span<const uint8_t> prepare;
  std::span<const uint8_t> prepare_msaa;
  std::span<const uint8_t> trace;
  std::span<const uint8_t> resolve;
  std::span<const uint8_t> denoise;
  std::span<const uint8_t> apply;
  std::span<const uint8_t> apply_msaa;
  std::span<const uint8_t> apply_msaa_pixel;
};
constexpr Passes PASSES = {
    .prepare = __light_bounce_prepare,
    .prepare_msaa = __light_bounce_prepare_ms,
    .trace = __light_bounce_trace,
    .resolve = __light_bounce_resolve,
    .denoise = __light_bounce_denoise,
    .apply = __light_bounce_apply,
    .apply_msaa = __light_bounce_apply_ms,
    .apply_msaa_pixel = __light_bounce_apply_ms_pixel,
};
#if __has_include(<embed/light_bounce_apply_sh.h>)
constexpr bool DIRECTIONAL_BUILT = true;
constexpr Passes DIRECTIONAL_PASSES = {
    .prepare = __light_bounce_prepare_sh,
    .prepare_msaa = __light_bounce_prepare_ms_sh,
    .trace = __light_bounce_trace_sh,
    .resolve = __light_bounce_resolve_sh,
    .denoise = __light_bounce_denoise_sh,
    .apply = __light_bounce_apply_sh,
    .apply_msaa = __light_bounce_apply_ms_sh,
    .apply_msaa_pixel = __light_bounce_apply_ms_pixel_sh,
};
#else
constexpr bool DIRECTIONAL_BUILT = false;
constexpr Passes DIRECTIONAL_PASSES = PASSES;
#endif

// The addon's views at t40-t48.
constexpr UINT VIEWS_SLOT = 40;
constexpr size_t LIGHT_VIEW = 0;     // the light copy
constexpr size_t HISTORY_VIEW = 1;   // the trace's last output, then the apply's bounce
constexpr size_t GBUFFER_VIEW = 2;   // the sun draw's 4 G-buffer channels
constexpr size_t PREPARED_VIEW = 6;  // the prepared light and geometry
constexpr size_t FRAMES_VIEW = 8;    // the resolve's last frame counts
constexpr UINT VIEW_COUNT = 9;
// Its constant buffers at b9-b12: the sun draw's lighting constants (the prepare's diffuse bound), the last frame's
// camera, the sun draw's camera, the Light Bounce constants.
constexpr UINT CONSTANTS_SLOT = 9;
constexpr UINT CONSTANTS_COUNT = 4;
constexpr size_t LIGHTING_CONSTANTS = 0;
constexpr size_t CAMERA_CONSTANTS = 2;
constexpr float HISTORY_SHARE = 0.95f;  // at most (about the last 20 frames; fewer where newly seen)
constexpr UINT PREPARED_LEVELS = 6;     // the prepared textures' own size and 1/2 to 1/32 of it
// Directional Light Bounce's views at t56-t59: a bounce target's (g, w) and zonal amplitude (t56-t57: the trace's for the
// resolve, the resolve's for the denoiser, the apply's), the last history's (t58-t59: the trace's Checkerboard, the
// resolve).
constexpr UINT SH_VIEWS_SLOT = 56;
constexpr UINT SH_VIEW_COUNT = 4;
// The denoiser's and the apply's half transport (light_bounce_denoise.hlsli, light_bounce_apply.hlsli): 0, as no value
// kept the quarter trace's mean light within 1% of the full trace's in test/tw_bounce_sh's item 4 (0 the closest).
constexpr float DIRECTIONAL_TRANSPORT = 0.f;

// Directional Light Bounce's beside a bounce target (made with it on): (g, w) RGBA16F, the zonal amplitude R16F.
struct ShTargets {
  frame_history::Target direction;
  frame_history::Target zonal;
};

// A prepared texture: the prepare draws its first level, light_bounce_levels each next one from the one above; the trace
// reads every level.
struct PreparedTarget {
  ComPtr<ID3D11Texture2D> texture;
  std::array<ComPtr<ID3D11RenderTargetView>, PREPARED_LEVELS> level_rtvs;
  std::array<ComPtr<ID3D11ShaderResourceView>, PREPARED_LEVELS> level_srvs;
  ComPtr<ID3D11ShaderResourceView> srv;  // every level
};

// Made on the game's device, again when it changes.
struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  bool failed = false;
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> prepare;
  ComPtr<ID3D11PixelShader> prepare_msaa;
  ComPtr<ID3D11PixelShader> levels;
  ComPtr<ID3D11PixelShader> trace;
  ComPtr<ID3D11PixelShader> resolve;
  ComPtr<ID3D11PixelShader> denoise;
  ComPtr<ID3D11PixelShader> apply;
  ComPtr<ID3D11PixelShader> apply_msaa;
  ComPtr<ID3D11PixelShader> apply_msaa_pixel;
  ComPtr<ID3D11BlendState> replace_blend;
  ComPtr<ID3D11BlendState> add_blend;
  ComPtr<ID3D11BlendState> export_blend;  // add_blend with A6's export at RT1 unblended (pass dump frames)
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11DepthStencilState> no_depth;
  ComPtr<ID3D11Buffer> constants;
  LightBounceConstants uploaded = {};
  ComPtr<ID3D11Buffer> previous_camera;
  // The light buffer's copy (its size); the prepared light and geometry and the two histories (1 / scale of it).
  D3D11_TEXTURE2D_DESC light_desc = {};
  DXGI_FORMAT light_view_format = DXGI_FORMAT_UNKNOWN;
  UINT bounce_scale = 0;
  ComPtr<ID3D11Texture2D> light_copy;
  ComPtr<ID3D11ShaderResourceView> light_copy_srv;
  // D5 with the game's MSAA: the light's samples (the apply reads its sample's at t40), made at the first rounding apply
  // (none while D5 is off: 133 MB at 4K 4x); failed: not tried again until the textures are made again.
  ComPtr<ID3D11Texture2D> light_samples;
  ComPtr<ID3D11ShaderResourceView> light_samples_srv;
  bool light_samples_failed = false;
  // B5-c (pass dump frames, an R11G11B10F light without MSAA): the apply's source (today's, blend off; alpha 0 where it
  // drew, 1 elsewhere) and the raw arm (today's apply added into a copy of the light as the draw left it). A6: the export,
  // the apply draw's own `added` at its SV_Target1 (blend off; alpha 0 where it drew, 1 elsewhere).
  frame_history::Target apply_source;
  frame_history::Target raw_arm;
  frame_history::Target apply_export;
  PreparedTarget prepared_light;
  PreparedTarget prepared_geometry;
  UINT prepared_levels = 0;
  frame_history::Target traced;  // this frame's trace
  std::array<frame_history::Target, 2> history;
  std::array<frame_history::Target, 2> history_frames;  // each history's frame count per texel
  size_t history_index = 0;  // the one the last resolve wrote
  frame_history::Target denoised;
  // Directional Light Bounce's (none while it is off).
  bool directional = false;
  ShTargets traced_sh;
  std::array<ShTargets, 2> history_sh;
  ShTargets denoised_sh;
  bool sh_traced = false;  // the last trace was the screen-space one with it on (the rays' have none)
  bool traced_rays = false;  // `traced` holds the rays' bounce (the screen-space trace writes over it)
  uint64_t traced_frame = UINT64_MAX;
  float texel_centre = 0.f;  // the last trace's LightBounceConstants::texel_centre (its history's)
};

// Q6's census of the sun draws (d_f16_audit_1212 5): each kind logged once (its shader, indexed, vertex or index count,
// instances, topology; its first viewport with it: a viewport is not part of the kind, so the DLSS render scale and
// resolution changes add none), at most CENSUS_KINDS kinds.
struct CensusKind {
  uint32_t shader_hash = 0u;
  bool indexed = false;
  uint32_t count = 0u;
  uint32_t instances = 0u;
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  bool operator==(const CensusKind&) const = default;
};
constexpr size_t CENSUS_KINDS = 64;

struct Runtime {
  std::shared_mutex mutex;
  // Set by the addon every present.
  LightBounceConstants settings = {};
  uint64_t frame = 0;
  UINT display_width = 0;
  UINT display_height = 0;
  bool apply_per_pixel = false;  // with the game's MSAA
  bool denoise = false;
  bool directional = false;
  apply_rounding::Switch round_apply_switch = apply_rounding::Switch::LISTED;
  bool census_target_logged = false;
  std::vector<CensusKind> census;
  DeviceObjects objects;
};

// 2^`exponent` (0 to `most`).
inline float PowerOfTwo(float exponent, float most) {
  return static_cast<float>(1u << static_cast<uint32_t>(std::clamp(exponent, 0.f, most)));
}

static Runtime runtime;
// The trace through rays (rt_scene.hpp: the prepared light's first level, its texels' size and scale, the raw target;
// `traced_kept`: `traced` holds the rays' last bounce; false: the screen-space trace); null: off.
using RayTracedTrace = bool (*)(ID3D11DeviceContext* context, ID3D11Texture2D* prepared_light, UINT width, UINT height, UINT scale,
                                ID3D11Texture2D* traced, bool traced_kept);
static std::atomic<RayTracedTrace> ray_traced_trace = nullptr;

// The shaders and states on `device`, then the textures for this light buffer and scale (with `directional`
// Directional Light Bounce's too). Under the lock.
inline bool Prepare(ID3D11DeviceContext* context, ID3D11Device* device, const D3D11_TEXTURE2D_DESC& light_desc,
                    DXGI_FORMAT light_view_format, UINT scale, bool directional) {
  auto& objects = runtime.objects;
  if (objects.device.Get() != device) {
    objects = {};
    objects.device = device;
    D3D11_BLEND_DESC replace = {};
    replace.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    // Independent: the apply's SV_Target1 (A6's export) never writes into a target the game has bound beside its light
    // (RT1..7 write nothing); export: RT1 the export, unblended.
    D3D11_BLEND_DESC add = {.IndependentBlendEnable = TRUE};
    add.RenderTarget[0] = {
        .BlendEnable = TRUE,
        .SrcBlend = D3D11_BLEND_ONE,
        .DestBlend = D3D11_BLEND_ONE,
        .BlendOp = D3D11_BLEND_OP_ADD,
        .SrcBlendAlpha = D3D11_BLEND_ZERO,
        .DestBlendAlpha = D3D11_BLEND_ONE,
        .BlendOpAlpha = D3D11_BLEND_OP_ADD,
        .RenderTargetWriteMask = static_cast<UINT8>(D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN
                                                    | D3D11_COLOR_WRITE_ENABLE_BLUE),
    };
    D3D11_BLEND_DESC with_export = add;
    with_export.RenderTarget[1].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    const D3D11_RASTERIZER_DESC rasterizer = {
        .FillMode = D3D11_FILL_SOLID,
        .CullMode = D3D11_CULL_NONE,
        .DepthClipEnable = TRUE,
    };
    const D3D11_DEPTH_STENCIL_DESC no_depth = {};
    const D3D11_BUFFER_DESC constants = {
        .ByteWidth = sizeof(LightBounceConstants),
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    objects.failed =
        FAILED(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr, objects.full_screen.GetAddressOf()))
        || FAILED(device->CreatePixelShader(__light_bounce_levels.data(), __light_bounce_levels.size(), nullptr, objects.levels.GetAddressOf()))
        || FAILED(device->CreateBlendState(&replace, objects.replace_blend.GetAddressOf()))
        || FAILED(device->CreateBlendState(&add, objects.add_blend.GetAddressOf()))
        || FAILED(device->CreateBlendState(&with_export, objects.export_blend.GetAddressOf()))
        || FAILED(device->CreateRasterizerState(&rasterizer, objects.rasterizer.GetAddressOf()))
        || FAILED(device->CreateDepthStencilState(&no_depth, objects.no_depth.GetAddressOf()))
        || FAILED(device->CreateBuffer(&constants, nullptr, objects.constants.GetAddressOf()));
    if (objects.failed) renodx::utils::log::w("[Total War] Light Bounce: could not create its shaders: off.");
  }
  if (objects.failed) return false;
  if (objects.light_copy && objects.light_desc.Width == light_desc.Width && objects.light_desc.Height == light_desc.Height
      && objects.light_desc.Format == light_desc.Format
      && objects.light_desc.SampleDesc.Count == light_desc.SampleDesc.Count
      && objects.light_view_format == light_view_format && objects.bounce_scale == scale
      && objects.directional == directional) {
    return true;
  }
  objects.light_copy.Reset();
  objects.light_copy_srv.Reset();
  objects.light_samples.Reset();
  objects.light_samples_srv.Reset();
  objects.light_samples_failed = false;
  objects.apply_source = {};
  objects.raw_arm = {};
  objects.apply_export = {};
  objects.prepared_light = {};
  objects.prepared_geometry = {};
  objects.traced = {};
  objects.history = {};
  objects.history_frames = {};
  objects.denoised = {};
  objects.traced_sh = {};
  objects.history_sh = {};
  objects.denoised_sh = {};
  objects.sh_traced = false;
  objects.traced_rays = false;
  objects.light_desc = light_desc;
  objects.light_view_format = light_view_format;
  objects.bounce_scale = scale;
  objects.directional = directional;
  // Its passes' builds for it (Passes).
  const Passes& passes = (directional ? DIRECTIONAL_PASSES : PASSES);
  const auto make_pass = [&](std::span<const uint8_t> code, ComPtr<ID3D11PixelShader>* shader) {
    return SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader->ReleaseAndGetAddressOf()));
  };
  objects.failed = !(make_pass(passes.prepare, &objects.prepare) && make_pass(passes.prepare_msaa, &objects.prepare_msaa)
                     && make_pass(passes.trace, &objects.trace) && make_pass(passes.resolve, &objects.resolve)
                     && make_pass(passes.denoise, &objects.denoise) && make_pass(passes.apply, &objects.apply)
                     && make_pass(passes.apply_msaa, &objects.apply_msaa)
                     && make_pass(passes.apply_msaa_pixel, &objects.apply_msaa_pixel));
  if (objects.failed) {
    renodx::utils::log::w("[Total War] Light Bounce: could not create its passes (Directional Light Bounce ",
                          (directional ? "on" : "off"), "): off.");
    return false;
  }
  // Single-sampled (with the game's MSAA its resolve).
  D3D11_TEXTURE2D_DESC copy = light_desc;
  copy.SampleDesc = {.Count = 1};
  copy.Usage = D3D11_USAGE_DEFAULT;
  copy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  copy.CPUAccessFlags = 0;
  copy.MiscFlags = 0;
  const D3D11_SHADER_RESOURCE_VIEW_DESC copy_view = {
      .Format = light_view_format,
      .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
      .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1},
  };
  const UINT width = (light_desc.Width + scale - 1) / scale;
  const UINT height = (light_desc.Height + scale - 1) / scale;
  objects.prepared_levels = std::min<UINT>(PREPARED_LEVELS, std::bit_width(std::max(width, height)));
  const auto make_prepared = [&](DXGI_FORMAT format, PreparedTarget* prepared) {
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = width,
        .Height = height,
        .MipLevels = objects.prepared_levels,
        .ArraySize = 1,
        .Format = format,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
    };
    if (FAILED(device->CreateTexture2D(&desc, nullptr, prepared->texture.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(prepared->texture.Get(), nullptr, prepared->srv.GetAddressOf()))) {
      return false;
    }
    for (UINT level = 0; level < objects.prepared_levels; ++level) {
      const D3D11_RENDER_TARGET_VIEW_DESC target_view = {
          .Format = format,
          .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
          .Texture2D = {.MipSlice = level},
      };
      const D3D11_SHADER_RESOURCE_VIEW_DESC level_view = {
          .Format = format,
          .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
          .Texture2D = {.MostDetailedMip = level, .MipLevels = 1},
      };
      if (FAILED(device->CreateRenderTargetView(prepared->texture.Get(), &target_view,
                                                prepared->level_rtvs[level].GetAddressOf()))
          || FAILED(device->CreateShaderResourceView(prepared->texture.Get(), &level_view,
                                                     prepared->level_srvs[level].GetAddressOf()))) {
        return false;
      }
    }
    return true;
  };
  const auto make_sh = [&](ShTargets* sh) {
    return frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &sh->direction)
           && frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16_FLOAT, &sh->zonal);
  };
  if (FAILED(device->CreateTexture2D(&copy, nullptr, objects.light_copy.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(objects.light_copy.Get(), &copy_view, objects.light_copy_srv.GetAddressOf()))
      || !make_prepared(DXGI_FORMAT_R11G11B10_FLOAT, &objects.prepared_light)
      || !make_prepared(DXGI_FORMAT_R32G32_UINT, &objects.prepared_geometry)
      || !frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.traced)
      || !frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.history[0])
      || !frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.history[1])
      || !frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16_FLOAT, &objects.history_frames[0])
      || !frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16_FLOAT, &objects.history_frames[1])
      || !frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.denoised)
      || (directional
          && !(make_sh(&objects.traced_sh) && make_sh(&objects.history_sh[0]) && make_sh(&objects.history_sh[1])
               && make_sh(&objects.denoised_sh)))) {
    renodx::utils::log::w("[Total War] Light Bounce: could not create its textures (", light_desc.Width, " x ",
                          light_desc.Height, ").");
    objects.light_copy.Reset();
    return false;
  }
  // No bounce and no history until the first trace (alpha 0: nothing there; Directional Light Bounce's: only with it).
  constexpr float NOTHING[4] = {0.f, 0.f, 0.f, 0.f};
  for (const frame_history::Target* target :
       {&objects.history[0], &objects.history[1], &objects.history_frames[0], &objects.history_frames[1], &objects.denoised,
        &objects.history_sh[0].direction, &objects.history_sh[0].zonal, &objects.history_sh[1].direction,
        &objects.history_sh[1].zonal, &objects.denoised_sh.direction, &objects.denoised_sh.zonal}) {
    if (target->rtv) {
      context->ClearRenderTargetView(target->rtv.Get(), NOTHING);
    }
  }
  objects.traced_frame = UINT64_MAX;
  return true;
}

}  // namespace internal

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
    // Other views' sun draws (the battle portrait's 3D) neither trace nor take the main view's bounce.
    if (!frame_history::MainViewport(native)) return {};
    auto& runtime = internal::runtime;
    const std::unique_lock lock(runtime.mutex);
    if (!(runtime.settings.strength > 0.f)) return {};

    std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_target_pointers = {};
    ComPtr<ID3D11DepthStencilView> game_depth;
    native->OMGetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(),
                               game_depth.GetAddressOf());
    for (size_t index = 0; index < game_targets.size(); ++index) game_targets[index].Attach(game_target_pointers[index]);
    if (!game_targets[0]) return {};
    ComPtr<ID3D11Resource> light_resource;
    game_targets[0]->GetResource(light_resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> light_texture;
    if (FAILED(light_resource.As(&light_texture))) return {};
    D3D11_TEXTURE2D_DESC light_desc = {};
    light_texture->GetDesc(&light_desc);
    if (light_desc.MipLevels != 1 || light_desc.ArraySize != 1
        || light_desc.Width != runtime.display_width || light_desc.Height != runtime.display_height) {
      return {};
    }
    D3D11_RENDER_TARGET_VIEW_DESC light_view = {};
    game_targets[0]->GetDesc(&light_view);
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    const auto scale = static_cast<UINT>(runtime.settings.scale);
    const bool msaa = (light_desc.SampleDesc.Count > 1);
    if (!internal::Prepare(native, device.Get(), light_desc, light_view.Format, scale, runtime.directional)) return {};
    auto& objects = runtime.objects;
    const auto& sun_draw = command.template GetCallbackData<T>();
    // D5 at this draw (apply_rounding::On; with MSAA only with the samples' copy, made at the first such draw).
    bool round_apply = apply_rounding::On(runtime.round_apply_switch, sun_draw.round_apply, light_view.Format);
    if (round_apply && msaa && !objects.light_samples && !objects.light_samples_failed) {
      D3D11_TEXTURE2D_DESC samples = light_desc;
      samples.Usage = D3D11_USAGE_DEFAULT;
      samples.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      samples.CPUAccessFlags = 0;
      samples.MiscFlags = 0;
      const D3D11_SHADER_RESOURCE_VIEW_DESC samples_view = {.Format = light_view.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS};
      if (FAILED(device->CreateTexture2D(&samples, nullptr, objects.light_samples.GetAddressOf()))
          || FAILED(device->CreateShaderResourceView(objects.light_samples.Get(), &samples_view, objects.light_samples_srv.GetAddressOf()))) {
        renodx::utils::log::w("[Total War] Light Bounce: could not create its MSAA light copy: the apply adds as it is.");
        objects.light_samples.Reset();
        objects.light_samples_srv.Reset();
        objects.light_samples_failed = true;
      }
    }
    if (msaa && !objects.light_samples) {
      round_apply = false;
    }
    runtime.settings.round_apply = (round_apply ? 1.f : 0.f);
    UINT viewport_count = 1;
    D3D11_VIEWPORT viewport = {};
    native->RSGetViewports(&viewport_count, &viewport);
    // Q6's census (d_f16_audit_1212 5): the light's format once, each kind of sun draw once (whether the copy was taken
    // before it this frame: a draw before it would find last frame's), at most CENSUS_KINDS of them.
    apply_rounding::LogTarget("Light Bounce", light_view.Format, &runtime.census_target_logged);
    if (runtime.census.size() < internal::CENSUS_KINDS) {
      D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
      native->IAGetPrimitiveTopology(&topology);
      internal::CensusKind kind = {
          .shader_hash = sun_draw.shader_hash,
          .indexed = std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>,
          .instances = command.arguments.instance_count,
          .topology = topology,
      };
      if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
        kind.count = command.arguments.index_count;
      } else {
        kind.count = command.arguments.vertex_count;
      }
      if (std::ranges::find(runtime.census, kind) == runtime.census.end()) {
        runtime.census.push_back(kind);
        renodx::utils::log::i(std::format(
            "[Total War] f16 census: sun draw 0x{:08X} standard {} indexed {} count {} instances {} topology {} viewport {} x {} at "
            "{}, {} msaa {} copy taken before it {} allow-listed {}",
            kind.shader_hash, sun_draw.standard, kind.indexed, kind.count, kind.instances, static_cast<int>(kind.topology),
            viewport.Width, viewport.Height, viewport.TopLeftX, viewport.TopLeftY, light_desc.SampleDesc.Count,
            objects.traced_frame == runtime.frame, sun_draw.round_apply));
        if (runtime.census.size() == internal::CENSUS_KINDS) {
          renodx::utils::log::i("[Total War] f16 census: ", internal::CENSUS_KINDS, " sun draw kinds: the census is full, later kinds are not logged.");
        }
      }
    }
    runtime.settings.diffuse_rule = sun_draw.diffuse_rule;
    runtime.settings.sun_direction_first = static_cast<float>(sun_draw.sun_direction);
    runtime.settings.texel_centre = objects.texel_centre;
    runtime.settings.directional = (objects.sh_traced ? 1.f : 0.f);
    // `name`: the pass dump's. Unlike the compute sites, this pass does not stop on a mismatch: the game's draw ran
    // already and our state is half set, so it runs on to the normal end (restore + bypass).
    const auto upload = [&](const char* name) {
      if (!pass_dump::Bytes(name, &runtime.settings, sizeof(LightBounceConstants))) {
        // No-op: Bytes lists the mismatch for the replay (bounce.sun_draw is not replayed).
      }
      if (std::memcmp(&objects.uploaded, &runtime.settings, sizeof(LightBounceConstants)) != 0) {
        native->UpdateSubresource(objects.constants.Get(), 0, nullptr, &runtime.settings, 0, 0);
        objects.uploaded = runtime.settings;
      }
    };

    // The game's draw first.
    frame_history::DrawAgain(native, command.arguments);

    // Pass dump (test only): from after the game's draw (the light buffer as it left it) to after the apply: the inputs,
    // the outputs before and after, and the CPU state the replay sets.
    const pass_dump::Pass dump(native, "bounce.sun_draw");
    if (pass_dump::Recording()) {
      pass_dump::Value("bounce.frame", runtime.frame);
      pass_dump::Value("bounce.traced_frame", objects.traced_frame);
      pass_dump::Value("bounce.history_index", objects.history_index);
      pass_dump::Value("bounce.sh_traced", objects.sh_traced);
      pass_dump::Value("bounce.texel_centre", objects.texel_centre);
      pass_dump::Value("bounce.standard", sun_draw.standard);
      pass_dump::Value("bounce.gbuffer_slot", sun_draw.gbuffer_slot);
      pass_dump::Value("bounce.camera_slot", sun_draw.camera_slot);
      pass_dump::Value("bounce.denoise", runtime.denoise);
      pass_dump::Value("bounce.directional", runtime.directional);
      pass_dump::Value("bounce.apply_per_pixel", runtime.apply_per_pixel);
      pass_dump::Value("bounce.ray_traced", internal::ray_traced_trace.load() != nullptr);
      pass_dump::Value("bridge.reconstructing", dlaa_bridge::bridge.reconstructing);
      pass_dump::Value("bridge.nrd_bounce", dlaa_bridge::bridge.nrd_bounce);
      pass_dump::Value("bounce.shader_hash", sun_draw.shader_hash);
      pass_dump::Value("bounce.round_apply", round_apply);
      pass_dump::Resource(native, "bounce.light", light_texture.Get());
      pass_dump::Resource(native, "bounce.light_copy", objects.light_copy.Get());
      pass_dump::Resource(native, "bounce.prepared_light", objects.prepared_light.texture.Get());
      pass_dump::Resource(native, "bounce.prepared_geometry", objects.prepared_geometry.texture.Get());
      pass_dump::Resource(native, "bounce.traced", objects.traced.texture.Get());
      pass_dump::Resource(native, "bounce.history_0", objects.history[0].texture.Get());
      pass_dump::Resource(native, "bounce.history_1", objects.history[1].texture.Get());
      pass_dump::Resource(native, "bounce.history_frames_0", objects.history_frames[0].texture.Get());
      pass_dump::Resource(native, "bounce.history_frames_1", objects.history_frames[1].texture.Get());
      pass_dump::Resource(native, "bounce.denoised", objects.denoised.texture.Get());
      pass_dump::Resource(native, "bounce.traced_sh_direction", objects.traced_sh.direction.texture.Get());
      pass_dump::Resource(native, "bounce.traced_sh_zonal", objects.traced_sh.zonal.texture.Get());
      pass_dump::Resource(native, "bounce.history_sh_0_direction", objects.history_sh[0].direction.texture.Get());
      pass_dump::Resource(native, "bounce.history_sh_0_zonal", objects.history_sh[0].zonal.texture.Get());
      pass_dump::Resource(native, "bounce.history_sh_1_direction", objects.history_sh[1].direction.texture.Get());
      pass_dump::Resource(native, "bounce.history_sh_1_zonal", objects.history_sh[1].zonal.texture.Get());
      pass_dump::Resource(native, "bounce.denoised_sh_direction", objects.denoised_sh.direction.texture.Get());
      pass_dump::Resource(native, "bounce.denoised_sh_zonal", objects.denoised_sh.zonal.texture.Get());
      pass_dump::Resource(native, "bounce.previous_camera", objects.previous_camera.Get());
    }
    upload("bounce.constants");

    ComPtr<ID3D11PixelShader> game_shader;
    native->PSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
    std::array<ID3D11ShaderResourceView*, internal::VIEW_COUNT> game_views = {};
    native->PSGetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, game_views.data());
    // Directional Light Bounce's slots only with it on.
    std::array<ID3D11ShaderResourceView*, internal::SH_VIEW_COUNT> game_sh_views = {};
    if (objects.directional) {
      native->PSGetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, game_sh_views.data());
    }
    std::array<ID3D11Buffer*, internal::CONSTANTS_COUNT> game_constants = {};
    native->PSGetConstantBuffers(internal::CONSTANTS_SLOT, internal::CONSTANTS_COUNT, game_constants.data());
    ComPtr<ID3D11BlendState> game_blend;
    std::array<FLOAT, 4> game_blend_factor = {};
    UINT game_sample_mask = 0;
    native->OMGetBlendState(game_blend.GetAddressOf(), game_blend_factor.data(), &game_sample_mask);

    // This draw's G-buffer and camera at the addon's slots, with the last frame's camera and the constants.
    std::array<ID3D11ShaderResourceView*, internal::VIEW_COUNT> inputs = {};
    std::array<ID3D11ShaderResourceView*, internal::SH_VIEW_COUNT> sh_inputs = {};
    native->PSGetShaderResources(sun_draw.gbuffer_slot, 4, &inputs[internal::GBUFFER_VIEW]);
    std::array<ID3D11Buffer*, internal::CONSTANTS_COUNT> constants = {
        nullptr, objects.previous_camera.Get(), nullptr, objects.constants.Get()};
    native->PSGetConstantBuffers(sun_draw.lighting_slot, 1, &constants[internal::LIGHTING_CONSTANTS]);
    native->PSGetConstantBuffers(sun_draw.camera_slot, 1, &constants[internal::CAMERA_CONSTANTS]);
    native->PSSetConstantBuffers(internal::CONSTANTS_SLOT, internal::CONSTANTS_COUNT, constants.data());
    // The prepare and the trace, once a frame after the first standard draw, with the addon's full-screen triangle over
    // the game's viewport / scale (no depth / stencil: every texel). The game's vertex stage, input, viewports,
    // rasterizer, depth / stencil state and targets are put back after.
    const bool sh = objects.directional;  // the passes' *_sh shaders (Time Each Pass's marks: their embed names)
    bool light_copied = false;  // the copy taken right after this draw over its viewport (D5's refresh not needed)
    if (sun_draw.standard && objects.traced_frame != runtime.frame) {
      ComPtr<ID3D11VertexShader> game_vertex_shader;
      native->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
      ComPtr<ID3D11InputLayout> game_layout;
      native->IAGetInputLayout(game_layout.GetAddressOf());
      D3D11_PRIMITIVE_TOPOLOGY game_topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
      native->IAGetPrimitiveTopology(&game_topology);
      std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_viewports = {};
      UINT game_viewport_count = static_cast<UINT>(game_viewports.size());
      native->RSGetViewports(&game_viewport_count, game_viewports.data());
      ComPtr<ID3D11RasterizerState> game_rasterizer;
      native->RSGetState(game_rasterizer.GetAddressOf());
      ComPtr<ID3D11DepthStencilState> game_depth_state;
      UINT game_stencil_reference = 0;
      native->OMGetDepthStencilState(game_depth_state.GetAddressOf(), &game_stencil_reference);

      const D3D11_VIEWPORT& game_viewport = game_viewports[0];
      const D3D11_VIEWPORT trace_viewport = {
          .TopLeftX = std::floor(game_viewport.TopLeftX / scale),
          .TopLeftY = std::floor(game_viewport.TopLeftY / scale),
          .Width = std::ceil(game_viewport.Width / scale),
          .Height = std::ceil(game_viewport.Height / scale),
          .MaxDepth = 1.f,
      };
      if (const pass_timing::OwnPass mark(native, "light_bounce_light_copy", pass_timing::Stage::NONE); msaa) {
        native->ResolveSubresource(objects.light_copy.Get(), 0, light_texture.Get(), 0, light_view.Format);
      } else {
        // Only the texels the prepare reads: `scale` a side for each pixel of the trace's viewport (all of them at 100%; below it
        // the view is the texture's top-left part, and the rest was three quarters of the copy at half the size).
        const D3D11_BOX read = {
            .left = static_cast<UINT>(trace_viewport.TopLeftX) * scale,
            .top = static_cast<UINT>(trace_viewport.TopLeftY) * scale,
            .front = 0,
            .right = std::min(objects.light_desc.Width, static_cast<UINT>(trace_viewport.TopLeftX + trace_viewport.Width) * scale),
            .bottom = std::min(objects.light_desc.Height, static_cast<UINT>(trace_viewport.TopLeftY + trace_viewport.Height) * scale),
            .back = 1,
        };
        native->CopySubresourceRegion(objects.light_copy.Get(), 0, read.left, read.top, 0, light_texture.Get(), 0, &read);
        light_copied = static_cast<float>(read.left) <= game_viewport.TopLeftX && static_cast<float>(read.top) <= game_viewport.TopLeftY
                       && static_cast<float>(read.right) >= game_viewport.TopLeftX + game_viewport.Width
                       && static_cast<float>(read.bottom) >= game_viewport.TopLeftY + game_viewport.Height;
      }
      // The view's part of the prepared textures (all of them at 100%; the top-left with the DLSS render scale).
      D3D11_TEXTURE2D_DESC prepared_desc = {};
      objects.prepared_light.texture->GetDesc(&prepared_desc);
      runtime.settings.region_width = trace_viewport.Width;
      runtime.settings.region_height = trace_viewport.Height;
      runtime.settings.level0_width = static_cast<float>(prepared_desc.Width);
      // Directional Light Bounce's block normal only for the screen-space trace (the rays' predicted by their hook: they
      // read the prepared normals too; should they fail, the screen-space trace takes the top-left's, w pinned there).
      const internal::RayTracedTrace ray_traced = internal::ray_traced_trace.load(std::memory_order_relaxed);
      runtime.settings.directional = ((objects.directional && ray_traced == nullptr) ? 1.f : 0.f);
      upload("bounce.constants_prepare");
      native->OMSetBlendState(objects.replace_blend.Get(), nullptr, 0xFFFFFFFF);
      native->OMSetDepthStencilState(objects.no_depth.Get(), 0);
      native->RSSetState(objects.rasterizer.Get());
      native->RSSetViewports(1, &trace_viewport);
      native->IASetInputLayout(nullptr);
      native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      native->VSSetShader(objects.full_screen.Get(), nullptr, 0);

      // The prepare: the light copy and the G-buffer (and the last trace's output) into the prepared light and geometry.
      inputs[internal::LIGHT_VIEW] = objects.light_copy_srv.Get();
      inputs[internal::HISTORY_VIEW] = objects.history[objects.history_index].srv.Get();
      native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, inputs.data());
      ID3D11RenderTargetView* prepared[] = {objects.prepared_light.level_rtvs[0].Get(),
                                            objects.prepared_geometry.level_rtvs[0].Get()};
      native->OMSetRenderTargets(2, prepared, nullptr);
      const ComPtr<ID3D11PixelShader>& prepare = (msaa ? objects.prepare_msaa : objects.prepare);
      native->PSSetShader(prepare.Get(), nullptr, 0);
      {
        const pass_timing::OwnPass mark(native,
                                        msaa ? (sh ? "light_bounce_prepare_ms_sh" : "light_bounce_prepare_ms")
                                             : (sh ? "light_bounce_prepare_sh" : "light_bounce_prepare"),
                                        pass_timing::Stage::PIXEL);
        native->Draw(3, 0);
      }

      // The trace through rays when ray tracing has it, or their last bounce kept (TraceLightBounce; the prepared
      // textures no longer targets: it reads their first level).
      native->OMSetRenderTargets(0, nullptr, nullptr);
      const bool rays = ray_traced != nullptr
                        && ray_traced(native, objects.prepared_light.texture.Get(), static_cast<UINT>(trace_viewport.Width),
                                      static_cast<UINT>(trace_viewport.Height), scale, objects.traced.texture.Get(),
                                      objects.traced_rays);
      objects.traced_rays = rays;
      // The apply weighs the texels where this trace took them: the rays' at their block's centre pixel (scale / 2 off the
      // top-left the screen-space trace's sit at: weighed there, their light, torches' too, came out that far toward the
      // top-left; at a crack, light from its lit side onto the dark one).
      objects.texel_centre = rays ? static_cast<float>(scale / 2) : 0.f;
      runtime.settings.texel_centre = objects.texel_centre;
      // Directional Light Bounce: the screen-space trace's (the rays' have none: the bounce as without it).
      objects.sh_traced = objects.directional && !rays;
      runtime.settings.directional = (objects.sh_traced ? 1.f : 0.f);
      upload("bounce.constants_trace");
      // Else the prepared light and geometry's levels, each from the one above (that level only, at t46-t47).
      if (!rays) {
        const pass_timing::OwnPass mark(native, "light_bounce_levels", pass_timing::Stage::PIXEL);
        native->PSSetShader(objects.levels.Get(), nullptr, 0);
        for (UINT level = 1; level < objects.prepared_levels; ++level) {
          ID3D11RenderTargetView* level_targets[] = {objects.prepared_light.level_rtvs[level].Get(),
                                                     objects.prepared_geometry.level_rtvs[level].Get()};
          native->OMSetRenderTargets(2, level_targets, nullptr);
          ID3D11ShaderResourceView* above[] = {objects.prepared_light.level_srvs[level - 1].Get(),
                                               objects.prepared_geometry.level_srvs[level - 1].Get()};
          native->PSSetShaderResources(internal::VIEWS_SLOT + internal::PREPARED_VIEW, 2, above);
          const D3D11_VIEWPORT level_viewport = {
              .Width = static_cast<FLOAT>(std::max(1u, prepared_desc.Width >> level)),
              .Height = static_cast<FLOAT>(std::max(1u, prepared_desc.Height >> level)),
              .MaxDepth = 1.f,
          };
          native->RSSetViewports(1, &level_viewport);
          native->Draw(3, 0);
        }
        native->RSSetViewports(1, &trace_viewport);
      }

      // The screen-space trace (the last history at t41 for Checkerboard), the resolve into the other history and its frame counts
      // (this frame's trace at t40, the last history at t41, its counts at t48), with the Denoiser its output smoothed
      // (at t40) into the denoised target. Each target set before its input, so no texture is bound as both. Directional
      // Light Bounce's targets beside each (their SV_Target after the pass' own; none while it is off: those slots
      // unbound) and views at t56-t59.
      // Each pass a Time Each Pass line (`name`: its shader's).
      const auto pass = [&](const char* name, std::initializer_list<const frame_history::Target*> targets, ID3D11PixelShader* shader) {
        const pass_timing::OwnPass mark(native, name, pass_timing::Stage::PIXEL);
        std::array<ID3D11RenderTargetView*, 4> rtvs = {};
        UINT count = 0;
        for (const frame_history::Target* target : targets) {
          rtvs[count++] = target->rtv.Get();
        }
        native->OMSetRenderTargets(count, rtvs.data(), nullptr);
        native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, inputs.data());
        if (objects.directional) {
          native->PSSetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, sh_inputs.data());
        }
        native->PSSetShader(shader, nullptr, 0);
        native->Draw(3, 0);
      };
      const size_t previous_index = objects.history_index;
      objects.history_index ^= 1;
      const internal::ShTargets& previous_sh = objects.history_sh[previous_index];
      const internal::ShTargets& resolved_sh = objects.history_sh[objects.history_index];
      inputs[internal::LIGHT_VIEW] = nullptr;
      inputs[internal::HISTORY_VIEW] = objects.history[previous_index].srv.Get();
      inputs[internal::PREPARED_VIEW] = objects.prepared_light.srv.Get();
      inputs[internal::PREPARED_VIEW + 1] = objects.prepared_geometry.srv.Get();
      sh_inputs = {nullptr, nullptr, previous_sh.direction.srv.Get(), previous_sh.zonal.srv.Get()};
      if (!rays) {
        pass(sh ? "light_bounce_trace_sh" : "light_bounce_trace", {&objects.traced, &objects.traced_sh.direction, &objects.traced_sh.zonal},
             objects.trace.Get());
      }
      // The resolve over frames also under Ray Reconstruction (ATN's debug33: the rays' trace applied as traced, RR alone,
      // was noisier); the denoiser not (Update).
      inputs[internal::LIGHT_VIEW] = objects.traced.srv.Get();
      inputs[internal::FRAMES_VIEW] = objects.history_frames[previous_index].srv.Get();
      sh_inputs[0] = objects.traced_sh.direction.srv.Get();
      sh_inputs[1] = objects.traced_sh.zonal.srv.Get();
      pass(sh ? "light_bounce_resolve_sh" : "light_bounce_resolve",
           {&objects.history[objects.history_index], &objects.history_frames[objects.history_index], &resolved_sh.direction, &resolved_sh.zonal},
           objects.resolve.Get());
      inputs[internal::FRAMES_VIEW] = nullptr;
      if (runtime.denoise) {
        inputs[internal::LIGHT_VIEW] = objects.history[objects.history_index].srv.Get();
        inputs[internal::HISTORY_VIEW] = nullptr;
        sh_inputs = {resolved_sh.direction.srv.Get(), resolved_sh.zonal.srv.Get(), nullptr, nullptr};
        pass(sh ? "light_bounce_denoise_sh" : "light_bounce_denoise", {&objects.denoised, &objects.denoised_sh.direction, &objects.denoised_sh.zonal},
             objects.denoise.Get());
      }

      // This frame's camera for the next trace.
      if (constants[internal::CAMERA_CONSTANTS] != nullptr) {
        frame_history::KeepCamera(device.Get(), native, constants[internal::CAMERA_CONSTANTS],
                                  std::addressof(objects.previous_camera));
      }

      native->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
      native->IASetInputLayout(game_layout.Get());
      native->IASetPrimitiveTopology(game_topology);
      native->RSSetViewports(game_viewport_count, game_viewports.data());
      native->RSSetState(game_rasterizer.Get());
      native->OMSetDepthStencilState(game_depth_state.Get(), game_stencil_reference);
      native->OMSetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(),
                                 game_depth.Get());
      objects.traced_frame = runtime.frame;
    }
    // The apply: the game's draw again (its pixels), added to the light buffer (the denoised bounce with the Denoiser).
    // D5: the light as this draw left it at t40 (the refresh rule, d_f16_audit_1212 4: every rounding apply takes it again
    // unless the copy was taken right after this same draw): with MSAA all its samples (D3D11 copies a multisampled
    // resource whole), else the draw's viewport.
    inputs[internal::LIGHT_VIEW] = nullptr;
    if (round_apply && msaa) {
      const pass_timing::OwnPass mark(native, "light_bounce_apply_light", pass_timing::Stage::NONE);
      native->CopyResource(objects.light_samples.Get(), light_texture.Get());
      inputs[internal::LIGHT_VIEW] = objects.light_samples_srv.Get();
    } else if (round_apply) {
      if (!light_copied) {
        const pass_timing::OwnPass mark(native, "light_bounce_apply_light", pass_timing::Stage::NONE);
        const D3D11_BOX view = {
            .left = static_cast<UINT>(std::max(0.f, std::floor(viewport.TopLeftX))),
            .top = static_cast<UINT>(std::max(0.f, std::floor(viewport.TopLeftY))),
            .front = 0,
            .right = std::min(light_desc.Width, static_cast<UINT>(std::ceil(viewport.TopLeftX + viewport.Width))),
            .bottom = std::min(light_desc.Height, static_cast<UINT>(std::ceil(viewport.TopLeftY + viewport.Height))),
            .back = 1,
        };
        native->CopySubresourceRegion(objects.light_copy.Get(), 0, view.left, view.top, 0, light_texture.Get(), 0, &view);
      }
      inputs[internal::LIGHT_VIEW] = objects.light_copy_srv.Get();
    }
    // B5-c (d_f16_audit_1212 4; pass dump frames, an R11G11B10F light without MSAA: the dump copies no multisampled
    // resource): the light as this draw left it into the raw arm, before the apply.
    bool source_dump = pass_dump::Recording() && !msaa && light_view.Format == DXGI_FORMAT_R11G11B10_FLOAT;
    // Made together, the export last (its view: all three made).
    if (source_dump && !objects.apply_export.srv) {
      source_dump = frame_history::MakeTarget(device.Get(), light_desc.Width, light_desc.Height, light_desc.Format, &objects.raw_arm)
                    && frame_history::MakeTarget(device.Get(), light_desc.Width, light_desc.Height, DXGI_FORMAT_R32G32B32A32_FLOAT,
                                                 &objects.apply_source)
                    && frame_history::MakeTarget(device.Get(), light_desc.Width, light_desc.Height, DXGI_FORMAT_R32G32B32A32_FLOAT,
                                                 &objects.apply_export);
    }
    if (source_dump) {
      native->CopyResource(objects.raw_arm.texture.Get(), light_texture.Get());
    }
    inputs[internal::HISTORY_VIEW] = runtime.denoise ? objects.denoised.srv.Get() : objects.history[objects.history_index].srv.Get();
    inputs[internal::PREPARED_VIEW] = nullptr;
    // Directional Light Bounce: the texels' trace normals (light_bounce_apply.hlsli).
    inputs[internal::PREPARED_VIEW + 1] = (objects.sh_traced ? objects.prepared_geometry.srv.Get() : nullptr);
    native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, inputs.data());
    if (objects.directional) {
      const internal::ShTargets& bounce_sh = (runtime.denoise ? objects.denoised_sh : objects.history_sh[objects.history_index]);
      sh_inputs = {bounce_sh.direction.srv.Get(), bounce_sh.zonal.srv.Get(), nullptr, nullptr};
      native->PSSetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, sh_inputs.data());
    }
    // A6 (fable_ctl_invalid_1214 A6.1): in a dump frame the apply draw itself (this one, D5's when it rounds) also writes
    // its own `added` (SV_Target1) unblended into the export: cleared to alpha 1, the apply writes 0 where it draws.
    constexpr std::array<FLOAT, 4> NOT_DRAWN = {0.f, 0.f, 0.f, 1.f};
    if (source_dump) {
      native->ClearRenderTargetView(objects.apply_export.rtv.Get(), NOT_DRAWN.data());
      const std::array<ID3D11RenderTargetView*, 2> apply_targets = {game_target_pointers[0], objects.apply_export.rtv.Get()};
      native->OMSetRenderTargets(static_cast<UINT>(apply_targets.size()), apply_targets.data(), game_depth.Get());
      native->OMSetBlendState(objects.export_blend.Get(), nullptr, 0xFFFFFFFF);
    } else {
      native->OMSetBlendState(objects.add_blend.Get(), nullptr, 0xFFFFFFFF);
    }
    const ComPtr<ID3D11PixelShader>& apply =
        (msaa ? (runtime.apply_per_pixel ? objects.apply_msaa_pixel : objects.apply_msaa) : objects.apply);
    native->PSSetShader(apply.Get(), nullptr, 0);
    {
      constexpr std::array<std::array<const char*, 2>, 3> APPLY_NAMES = {{{"light_bounce_apply", "light_bounce_apply_sh"},
                                                                          {"light_bounce_apply_ms", "light_bounce_apply_ms_sh"},
                                                                          {"light_bounce_apply_ms_pixel", "light_bounce_apply_ms_pixel_sh"}}};
      const pass_timing::OwnPass mark(native, APPLY_NAMES[msaa ? (runtime.apply_per_pixel ? 2 : 1) : 0][sh ? 1 : 0], pass_timing::Stage::PIXEL);
      frame_history::DrawAgain(native, command.arguments);
    }
    // B5-c: the same draw with today's apply into the source (blend off; cleared to alpha 1, the apply writes 0 where it
    // draws) and added into the raw arm, by the game's depth / stencil (its pixels).
    if (source_dump) {
      runtime.settings.round_apply = 0.f;
      upload("bounce.constants_source");
      native->ClearRenderTargetView(objects.apply_source.rtv.Get(), NOT_DRAWN.data());
      native->OMSetBlendState(objects.replace_blend.Get(), nullptr, 0xFFFFFFFF);
      native->OMSetRenderTargets(1, objects.apply_source.rtv.GetAddressOf(), game_depth.Get());
      frame_history::DrawAgain(native, command.arguments);
      native->OMSetBlendState(objects.add_blend.Get(), nullptr, 0xFFFFFFFF);
      native->OMSetRenderTargets(1, objects.raw_arm.rtv.GetAddressOf(), game_depth.Get());
      frame_history::DrawAgain(native, command.arguments);
      native->OMSetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(), game_depth.Get());
      pass_dump::Resource(native, "bounce.apply_source", objects.apply_source.texture.Get());
      pass_dump::Resource(native, "bounce.apply_raw_arm", objects.raw_arm.texture.Get());
      pass_dump::Resource(native, "bounce.apply_export", objects.apply_export.texture.Get());
    }

    native->PSSetShader(game_shader.Get(), nullptr, 0);
    native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, game_views.data());
    if (objects.directional) {
      native->PSSetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, game_sh_views.data());
    }
    native->PSSetConstantBuffers(internal::CONSTANTS_SLOT, internal::CONSTANTS_COUNT, game_constants.data());
    native->OMSetBlendState(game_blend.Get(), game_blend_factor.data(), game_sample_mask);
    for (auto* view : game_views) {
      if (view != nullptr) view->Release();
    }
    for (auto* view : game_sh_views) {
      if (view != nullptr) view->Release();
    }
    for (size_t index = internal::GBUFFER_VIEW; index < internal::PREPARED_VIEW; ++index) {
      if (inputs[index] != nullptr) inputs[index]->Release();
    }
    for (auto* buffer : game_constants) {
      if (buffer != nullptr) buffer->Release();
    }
    for (const size_t index : {internal::LIGHTING_CONSTANTS, internal::CAMERA_CONSTANTS}) {
      if (constants[index] != nullptr) constants[index]->Release();
    }
    return {.bypass = true};
  }
};

// Every present: the sliders and the main view's size (the display's; not looked up while it is off).
inline void Update(reshade::api::swapchain* swapchain, const Sliders& sliders) {
  reshade::api::resource_desc display = {};
  bool diffuse_light = false;
  apply_rounding::Switch round_apply_switch = apply_rounding::Switch::LISTED;
  if (sliders.strength > 0.f) {
    round_apply_switch = apply_rounding::ReadSwitch();
    display = swapchain->get_device()->get_resource_desc(swapchain->get_current_back_buffer());
    // R-687's diffuse light, for ATN's A/B before any row: RENODX_TW_BOUNCE_DIFFUSE=1, read every present while the
    // Light Bounce is on, so the test hooks' env.RENODX_TW_BOUNCE_DIFFUSE switches it within one run.
    std::array<char, 2> diffuse_switch = {};
    diffuse_light = GetEnvironmentVariableA("RENODX_TW_BOUNCE_DIFFUSE", diffuse_switch.data(),
                                            static_cast<DWORD>(diffuse_switch.size())) == 1
                    && diffuse_switch[0] == '1';
  }
  const bool temporal = (sliders.temporal != 0.f);
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.settings = {
      .strength = sliders.strength,
      .radius = sliders.radius,
      .thickness = sliders.thickness,
      .steps = 8.f * internal::PowerOfTwo(sliders.quality, 5.f),
      .slices = internal::PowerOfTwo(sliders.directions, 4.f),
      // Effects at Output Resolution: the render scale's steps of 2 off the divisor (the detail of 100%).
      .scale = internal::PowerOfTwo(sliders.resolution - frame_history::EffectSteps(), 3.f),
      .history = (temporal ? internal::HISTORY_SHARE : 0.f),
      .frame = (temporal ? static_cast<float>(internal::runtime.frame % 64) : 0.f),
      .bounces = std::clamp(sliders.multi_bounce, 0.f, 1.f),
      .checkerboard = ((temporal && sliders.checkerboard != 0.f) ? 1.f : 0.f),
      .backface = ((sliders.backface != 0.f) ? 1.f : 0.f),
      .auto_thickness = ((sliders.auto_thickness != 0.f) ? 1.f : 0.f),
      .transport = internal::DIRECTIONAL_TRANSPORT,
      .diffuse_light = (diffuse_light ? 1.f : 0.f),
  };
  internal::runtime.display_width = display.texture.width;
  internal::runtime.display_height = display.texture.height;
  internal::runtime.apply_per_pixel = (sliders.msaa_pixel != 0.f);
  internal::runtime.round_apply_switch = round_apply_switch;
  internal::runtime.directional = internal::DIRECTIONAL_BUILT && (sliders.directional != 0.f);
  // Ray Reconstruction or NRD denoises it (the bounce's resolve over frames stays: its texels are coarser).
  internal::runtime.denoise = (sliders.denoise != 0.f) && !dlaa_bridge::bridge.reconstructing && !dlaa_bridge::bridge.nrd_bounce;
  // Off: its memory back (Prepare makes it again).
  if (!(sliders.strength > 0.f) && internal::runtime.objects.device) {
    internal::runtime.objects = {};
  }
  ++internal::runtime.frame;
}

// The game's sun light draws (`draws`: the addon's, kept for as long as it is installed; with MSAA, their *_ms ones too).
// Not the unlit model's (no normals). After renodx::mods::shader::Use: its own callback on replaced sun shaders (their injection) first.
inline void Install(std::span<const SunDraw> draws) {
  for (const SunDraw& draw : draws) {
    renodx::utils::command_action::Register(
        OnSunDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW},
        &draw);
  }
  // Here because every Total War addon installs this module (and registers its OnDestroyDevice).
  reshade::register_event<reshade::addon_event::destroy_swapchain>(device_end::OnDestroySwapchain);
}

// Ray tracing's trace in place of the screen-space one (rt_scene.hpp; null: none).
inline void SetRayTracedTrace(internal::RayTracedTrace trace) {
  internal::ray_traced_trace.store(trace);
}

// Every present after Update, while ray tracing traces the Light Bounce (`on`): the rays at their own resolution (1 /
// 2^`resolution`, not the screen-space search's) and every texel each frame (no Checkerboard; ATN 2026-10-30: the
// screen-space search's resolution and Checkerboard made the rays' light coarse and noisy).
inline void SetRayTraced(bool on, float resolution) {
  if (!on) return;
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.settings.scale = internal::PowerOfTwo(resolution - frame_history::EffectSteps(), 3.f);
  internal::runtime.settings.checkerboard = 0.f;
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  device_end::Log(device, "device");
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::runtime.mutex);
  if (internal::runtime.objects.device.Get() != native) return;
  internal::runtime.objects = {};
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::destroy_swapchain>(device_end::OnDestroySwapchain);
  renodx::utils::command_action::Unregister(OnSunDraw);
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.objects = {};
}

}  // namespace twattila::light_bounce
