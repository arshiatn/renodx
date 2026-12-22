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

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./bound_slots.hpp"
#include "./camera_cut.hpp"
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
// (light_bounce_levels: the trace's far samples read them, in the texture cache; in Attila's 64-bit build, PLANES_BUILT,
// the planes of its samples first, light_bounce_planes), then the trace (light_bounce_trace)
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
// Attila's, Rome II's and Thrones' shadowless foliage skins: the cube at the normal is their second c7 / c6 read (their
// first is the sky sheen's, at the reflection).
constexpr uint32_t AMBIENT_SECOND_CUBE = UINT32_MAX - 2;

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
  // AMBIENT_SECOND_CUBE: the second; AMBIENT_AFTER_HARMONICS: Warhammer II's one place; AMBIENT_AFTER_HARMONICS_Z:
  // Warhammer's).
  uint32_t ambient_final_sites = 0;
  // The game's shadows-off build (no shadow term of its own): screen_space_shadows::Patch puts (1 - t49) on its sun colour.
  bool shadowless = false;
  // With `shadowless`: its first sun colour reads that take (1 - t49) twice, the skinlm builds' translucency lobe (2), as
  // their shadowed twins shadow it (screen_space_shadows::Patch's `lobe_reads`).
  uint32_t shadowless_lobe_reads = 0;
  // For its light_bounce.hlsli's BounceDiffuseAlbedo, where a game's sun shaders differ.
  float diffuse_rule = 0.f;
  // Warhammer III: its t_world_spherical_harmonics, for the sky rt_sun builds (UINT_MAX: rt_sun reads no texture).
  UINT sky_harmonics_slot = UINT_MAX;
  // Warhammer III: the slot of its environment_PS constants, its t_specular_array and its sampler (the same in its sun
  // shaders), for the sky rt_sun builds as the game's light probes see it (UINT_MAX: none).
  UINT environment_slot = UINT_MAX;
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
// The trace whose samples are pieces of their surfaces' planes, with the published reach (light_bounce_trace.hlsli
// LIGHT_BOUNCE_PLANES), the planes' pass and its own levels: where the add-on holds them, Attila's 64-bit build. Its 32-bit
// build and every other add-on keep the capped trace.
#if defined(_WIN64) && __has_include(<embed/light_bounce_trace_planes.h>)
constexpr bool PLANES_BUILT = true;
constexpr std::span<const uint8_t> SAMPLE_PLANES = __light_bounce_planes;
constexpr std::span<const uint8_t> SAMPLE_PLANES_MSAA = __light_bounce_planes_ms;
constexpr std::span<const uint8_t> LEVELS = __light_bounce_levels_texel;
constexpr std::span<const uint8_t> TRACE = __light_bounce_trace_planes;
constexpr std::span<const uint8_t> TRACE_DIRECTIONAL = __light_bounce_trace_planes_sh;
#else
constexpr bool PLANES_BUILT = false;
constexpr std::span<const uint8_t> SAMPLE_PLANES = {};
constexpr std::span<const uint8_t> SAMPLE_PLANES_MSAA = {};
constexpr std::span<const uint8_t> LEVELS = __light_bounce_levels;
constexpr std::span<const uint8_t> TRACE = __light_bounce_trace;
#if __has_include(<embed/light_bounce_apply_sh.h>)
constexpr std::span<const uint8_t> TRACE_DIRECTIONAL = __light_bounce_trace_sh;
#endif
#endif
constexpr Passes PASSES = {
    .prepare = __light_bounce_prepare,
    .prepare_msaa = __light_bounce_prepare_ms,
    .trace = TRACE,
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
    .trace = TRACE_DIRECTIONAL,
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
constexpr size_t RECEIVER_VIEW = 8;  // PLANES_BUILT's trace: the prepared geometry, the planes in its place at PREPARED_VIEW + 1
constexpr UINT VIEW_COUNT = 9;
// Its constant buffers at b9-b12: the sun draw's lighting constants (the prepare's diffuse bound), the last frame's
// camera, the sun draw's camera, the Light Bounce constants.
constexpr UINT CONSTANTS_SLOT = 9;
constexpr UINT CONSTANTS_COUNT = 4;
constexpr size_t LIGHTING_CONSTANTS = 0;
constexpr size_t CAMERA_CONSTANTS = 2;
constexpr float HISTORY_SHARE = 0.95f;  // at most (about the last 20 frames; fewer where newly seen; none under RR: Update)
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

// The picture line's readout (test only: RENODX_TW_BOUNCE_STEP=1, read once; d_r907_1209 10.6 / 10.13; Attila's alone:
// light_bounce_step): the light after each apply summed on the GPU over STEP_TILE x STEP_TILE tiles in 32-bit float into
// a staging copy a frame, read a frame later (Update: no stall) and added in double (the exact mean: its step no longer
// the light format's) into a ring with the frame's held bit (rt_core TraceLightBounce `held`), then a window of lines
// around each held frame (rt_core logs each hold with its calls since the sky: the dwell), at most STEP_WINDOWS.
static const bool step_readout = [] {
  std::array<char, 2> value = {};
  return GetEnvironmentVariableA("RENODX_TW_BOUNCE_STEP", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '1';
}();
constexpr uint64_t STEP_BEFORE = 120;
constexpr uint64_t STEP_AFTER = 60;
constexpr size_t STEP_RING = 192;
constexpr uint32_t STEP_WINDOWS = 4;
constexpr UINT STEP_TILE = 64;  // light_bounce_step's STEP_THREADS x STEP_TEXELS (run.ps1's R-907 bar holds them equal)
// The mean's step, relative to it: a tile's sum rounds 24 times at 2^-24 (16 adds in a thread, 8 tree levels; the
// double sum after adds no more), far above one texel's own quantum over the texel count (ours, from the shader).
constexpr double STEP_RELATIVE = 24.0 / 16777216.0;
struct StepMean {
  uint64_t frame = UINT64_MAX;
  std::array<double, 3> mean = {};
  bool held = false;
};

// Made on the game's device, again when it changes.
struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  bool failed = false;
  std::array<bool, 2> passes_failed = {};  // their builds (Passes) without and with Directional Light Bounce
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> prepare;
  ComPtr<ID3D11PixelShader> prepare_msaa;
  ComPtr<ID3D11PixelShader> planes;  // PLANES_BUILT's, as planes_msaa and prepared_planes
  ComPtr<ID3D11PixelShader> planes_msaa;
  ComPtr<ID3D11PixelShader> levels;
  ComPtr<ID3D11PixelShader> trace;
  ComPtr<ID3D11PixelShader> resolve;
  ComPtr<ID3D11PixelShader> denoise;
  ComPtr<ID3D11PixelShader> apply;
  ComPtr<ID3D11PixelShader> apply_msaa;
  ComPtr<ID3D11PixelShader> apply_msaa_pixel;
  ComPtr<ID3D11BlendState> replace_blend;
  ComPtr<ID3D11BlendState> add_blend;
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
  PreparedTarget prepared_light;
  PreparedTarget prepared_geometry;
  PreparedTarget prepared_planes;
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
  // A frame that shows the last frame's bounce (rt_core TraceLightBounce's `held`), and that bounce's texel_centre and
  // sh_traced (this frame's trace sets the two above for its own history).
  uint64_t held_frame = UINT64_MAX;
  float held_texel_centre = 0.f;
  bool held_sh = false;
  // The readout's (step_readout): the light's tile sums, their shader, their staging copies (even and odd frames) and the
  // frame each holds.
  ComPtr<ID3D11Texture2D> step_sums;
  ComPtr<ID3D11ComputeShader> step_reduce;
  std::array<ComPtr<ID3D11Texture2D>, 2> step_copies;
  std::array<uint64_t, 2> step_copied = {UINT64_MAX, UINT64_MAX};
};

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
  DeviceObjects objects;
  // The readout's (step_readout): the light's means, the held frame whose window is due, the windows logged, and
  // whether it stopped (STEP_WINDOWS logged, or the light or its objects refused).
  std::array<StepMean, STEP_RING> step_means = {};
  uint64_t step_held = UINT64_MAX;
  uint64_t step_logged_held = UINT64_MAX;
  uint32_t step_windows = 0;
  bool step_done = false;
};

// 2^`exponent` (0 to `most`).
inline float PowerOfTwo(float exponent, float most) {
  return static_cast<float>(1u << static_cast<uint32_t>(std::clamp(exponent, 0.f, most)));
}

static Runtime runtime;
// The trace through rays (rt_scene.hpp: the prepared light's first level, its texels' size and scale, the raw target;
// `traced_kept`: `traced` holds the rays' last bounce; false: the screen-space trace; `held`: in, the history holds this
// caller's traces since its targets were made; out, this frame shows its last frame's bounce); null: off.
using RayTracedTrace = bool (*)(ID3D11DeviceContext* context, ID3D11Texture2D* prepared_light, UINT width, UINT height, UINT scale,
                                ID3D11Texture2D* traced, bool traced_kept, bool* held);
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
    D3D11_BLEND_DESC add = {};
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
        || FAILED(device->CreatePixelShader(LEVELS.data(), LEVELS.size(), nullptr, objects.levels.GetAddressOf()))
        || (PLANES_BUILT
            && (FAILED(device->CreatePixelShader(SAMPLE_PLANES.data(), SAMPLE_PLANES.size(), nullptr, objects.planes.GetAddressOf()))
                || FAILED(device->CreatePixelShader(SAMPLE_PLANES_MSAA.data(), SAMPLE_PLANES_MSAA.size(), nullptr, objects.planes_msaa.GetAddressOf()))))
        || FAILED(device->CreateBlendState(&replace, objects.replace_blend.GetAddressOf()))
        || FAILED(device->CreateBlendState(&add, objects.add_blend.GetAddressOf()))
        || FAILED(device->CreateRasterizerState(&rasterizer, objects.rasterizer.GetAddressOf()))
        || FAILED(device->CreateDepthStencilState(&no_depth, objects.no_depth.GetAddressOf()))
        || FAILED(device->CreateBuffer(&constants, nullptr, objects.constants.GetAddressOf()));
    if (objects.failed) renodx::utils::log::w("[Total War] Light Bounce: could not create its shaders: off.");
  }
  if (objects.failed || objects.passes_failed[directional ? 1 : 0]) return false;
  if (objects.light_copy && objects.light_desc.Width == light_desc.Width && objects.light_desc.Height == light_desc.Height
      && objects.light_desc.Format == light_desc.Format
      && objects.light_desc.SampleDesc.Count == light_desc.SampleDesc.Count
      && objects.light_view_format == light_view_format && objects.bounce_scale == scale
      && objects.directional == directional) {
    return true;
  }
  objects.light_copy.Reset();
  objects.light_copy_srv.Reset();
  objects.prepared_light = {};
  objects.prepared_geometry = {};
  objects.prepared_planes = {};
  objects.traced = {};
  objects.history = {};
  objects.history_frames = {};
  objects.denoised = {};
  objects.traced_sh = {};
  objects.history_sh = {};
  objects.denoised_sh = {};
  objects.sh_traced = false;
  objects.step_sums.Reset();
  objects.step_reduce.Reset();
  objects.step_copies = {};
  objects.step_copied = {UINT64_MAX, UINT64_MAX};
  objects.traced_rays = false;
  objects.light_desc = light_desc;
  objects.light_view_format = light_view_format;
  objects.bounce_scale = scale;
  // Its passes' builds for it (Passes), made again only when it changes. Should they fail, Light Bounce stays off while
  // it stays so (the other's made again when it changes back).
  if (!objects.prepare || objects.directional != directional) {
    objects.directional = directional;
    const Passes& passes = (directional ? DIRECTIONAL_PASSES : PASSES);
    const auto make_pass = [&](std::span<const uint8_t> code, ComPtr<ID3D11PixelShader>* shader) {
      return SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader->ReleaseAndGetAddressOf()));
    };
    if (!(make_pass(passes.prepare, &objects.prepare) && make_pass(passes.prepare_msaa, &objects.prepare_msaa)
          && make_pass(passes.trace, &objects.trace) && make_pass(passes.resolve, &objects.resolve)
          && make_pass(passes.denoise, &objects.denoise) && make_pass(passes.apply, &objects.apply)
          && make_pass(passes.apply_msaa, &objects.apply_msaa) && make_pass(passes.apply_msaa_pixel, &objects.apply_msaa_pixel))) {
      objects.passes_failed[directional ? 1 : 0] = true;
      objects.prepare.Reset();
      renodx::utils::log::w("[Total War] Light Bounce: could not create its passes (Directional Light Bounce ",
                            (directional ? "on" : "off"), "): off with it.");
      return false;
    }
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
      || (PLANES_BUILT && !make_prepared(DXGI_FORMAT_R32G32_UINT, &objects.prepared_planes))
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
    runtime.settings.diffuse_rule = sun_draw.diffuse_rule;
    runtime.settings.sun_direction_first = static_cast<float>(sun_draw.sun_direction);
    bool shows_held = (objects.held_frame == runtime.frame);
    runtime.settings.texel_centre = (shows_held ? objects.held_texel_centre : objects.texel_centre);
    runtime.settings.directional = ((shows_held ? objects.held_sh : objects.sh_traced) ? 1.f : 0.f);
    // A camera cut (camera_cut::frame_cut): nothing of the last frames' bounce this frame (the resolve's history, the
    // Checkerboard's kept half, Multi-Bounce's light), as at the first trace. Update sets them again at the present.
    if (camera_cut::frame_cut.load(std::memory_order_relaxed)) {
      runtime.settings.history = 0.f;
      runtime.settings.checkerboard = 0.f;
      runtime.settings.bounces = 0.f;
    }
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
      pass_dump::Value("bounce.held_frame", objects.held_frame);
      pass_dump::Value("bounce.history_index", objects.history_index);
      pass_dump::Value("bounce.sh_traced", objects.sh_traced);
      pass_dump::Value("bounce.texel_centre", objects.texel_centre);
      pass_dump::Value("bounce.scale", objects.bounce_scale);
      pass_dump::Value("bounce.standard", sun_draw.standard);
      pass_dump::Value("bounce.gbuffer_slot", sun_draw.gbuffer_slot);
      pass_dump::Value("bounce.camera_slot", sun_draw.camera_slot);
      pass_dump::Value("bounce.denoise", runtime.denoise);
      pass_dump::Value("bounce.directional", runtime.directional);
      pass_dump::Value("bounce.apply_per_pixel", runtime.apply_per_pixel);
      pass_dump::Value("bounce.ray_traced", internal::ray_traced_trace.load() != nullptr);
      pass_dump::Value("bridge.reconstructing", dlaa_bridge::bridge.reconstructing);
      pass_dump::Value("bridge.nrd_bounce", dlaa_bridge::bridge.nrd_bounce);
      pass_dump::Resource(native, "bounce.light", light_texture.Get());
      pass_dump::Resource(native, "bounce.light_copy", objects.light_copy.Get());
      pass_dump::Resource(native, "bounce.prepared_light", objects.prepared_light.texture.Get());
      pass_dump::Resource(native, "bounce.prepared_geometry", objects.prepared_geometry.texture.Get());
      if (internal::PLANES_BUILT) {
        pass_dump::Resource(native, "bounce.prepared_planes", objects.prepared_planes.texture.Get());
      }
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
    BoundSlots<ID3D11ShaderResourceView, internal::VIEW_COUNT> game_views;
    native->PSGetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, game_views.data());
    // Directional Light Bounce's slots only with it on.
    BoundSlots<ID3D11ShaderResourceView, internal::SH_VIEW_COUNT> game_sh_views;
    if (objects.directional) {
      native->PSGetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, game_sh_views.data());
    }
    BoundSlots<ID3D11Buffer, internal::CONSTANTS_COUNT> game_constants;
    native->PSGetConstantBuffers(internal::CONSTANTS_SLOT, internal::CONSTANTS_COUNT, game_constants.data());
    ComPtr<ID3D11BlendState> game_blend;
    std::array<FLOAT, 4> game_blend_factor = {};
    UINT game_sample_mask = 0;
    native->OMGetBlendState(game_blend.GetAddressOf(), game_blend_factor.data(), &game_sample_mask);

    // This draw's G-buffer and camera at the addon's slots, with the last frame's camera and the constants.
    std::array<ID3D11ShaderResourceView*, internal::VIEW_COUNT> inputs = {};
    std::array<ID3D11ShaderResourceView*, internal::SH_VIEW_COUNT> sh_inputs = {};
    BoundSlots<ID3D11ShaderResourceView, internal::PREPARED_VIEW - internal::GBUFFER_VIEW> gbuffer;
    native->PSGetShaderResources(sun_draw.gbuffer_slot, static_cast<UINT>(gbuffer.size()), gbuffer.data());
    std::ranges::copy(gbuffer, inputs.begin() + internal::GBUFFER_VIEW);
    ComPtr<ID3D11Buffer> lighting;
    ComPtr<ID3D11Buffer> camera;
    native->PSGetConstantBuffers(sun_draw.lighting_slot, 1, lighting.GetAddressOf());
    native->PSGetConstantBuffers(sun_draw.camera_slot, 1, camera.GetAddressOf());
    const std::array<ID3D11Buffer*, internal::CONSTANTS_COUNT> constants = {lighting.Get(), objects.previous_camera.Get(), camera.Get(),
                                                                            objects.constants.Get()};
    static_assert(internal::LIGHTING_CONSTANTS == 0 && internal::CAMERA_CONSTANTS == 2);
    native->PSSetConstantBuffers(internal::CONSTANTS_SLOT, internal::CONSTANTS_COUNT, constants.data());
    // The prepare and the trace, once a frame after the first standard draw, with the addon's full-screen triangle over
    // the game's viewport / scale (no depth / stencil: every texel). The game's vertex stage, input, viewports,
    // rasterizer, depth / stencil state and targets are put back after.
    const bool sh = objects.directional;  // the passes' *_sh shaders (Time Each Pass's marks: their embed names)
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
      // In: the history holds this caller's traces since its targets were made; out: this frame shows its last
      // frame's bounce (TraceLightBounce `held`).
      // Under this module's lock (the passes after it use the objects a device's end would clear): rt_core's is taken
      // inside it, never the other way round.
      bool held = (objects.traced_frame != UINT64_MAX);
      const bool rays = ray_traced != nullptr
                        && ray_traced(native, objects.prepared_light.texture.Get(), static_cast<UINT>(trace_viewport.Width),
                                      static_cast<UINT>(trace_viewport.Height), scale, objects.traced.texture.Get(),
                                      objects.traced_rays, &held);
      objects.traced_rays = rays;
      if (rays && held) {
        objects.held_frame = runtime.frame;
        objects.held_texel_centre = objects.texel_centre;
        objects.held_sh = objects.sh_traced;
        shows_held = true;
      }
      // The apply weighs the texels where this trace took them: the rays' at their block's centre pixel (scale / 2 off the
      // top-left the screen-space trace's sit at: weighed there, their light, torches' too, came out that far toward the
      // top-left; at a crack, light from its lit side onto the dark one).
      objects.texel_centre = rays ? static_cast<float>(scale / 2) : 0.f;
      runtime.settings.texel_centre = objects.texel_centre;
      // Directional Light Bounce: the screen-space trace's (the rays' have none: the bounce as without it).
      objects.sh_traced = objects.directional && !rays;
      runtime.settings.directional = (objects.sh_traced ? 1.f : 0.f);
      upload("bounce.constants_trace");
      // Else the prepared light and geometry's levels (PLANES_BUILT: the planes', drawn first), each from the one above (that
      // level only, at t46-t47).
      const internal::PreparedTarget& sampled_geometry = (internal::PLANES_BUILT ? objects.prepared_planes : objects.prepared_geometry);
      if (!rays) {
        if (internal::PLANES_BUILT) {
          const pass_timing::OwnPass mark(native, msaa ? "light_bounce_planes_ms" : "light_bounce_planes", pass_timing::Stage::PIXEL);
          ID3D11RenderTargetView* planes_target = objects.prepared_planes.level_rtvs[0].Get();
          native->OMSetRenderTargets(1, &planes_target, nullptr);
          const ComPtr<ID3D11PixelShader>& planes = (msaa ? objects.planes_msaa : objects.planes);
          native->PSSetShader(planes.Get(), nullptr, 0);
          native->Draw(3, 0);
        }
        const pass_timing::OwnPass mark(native, "light_bounce_levels", pass_timing::Stage::PIXEL);
        native->PSSetShader(objects.levels.Get(), nullptr, 0);
        for (UINT level = 1; level < objects.prepared_levels; ++level) {
          ID3D11RenderTargetView* level_targets[] = {objects.prepared_light.level_rtvs[level].Get(),
                                                     sampled_geometry.level_rtvs[level].Get()};
          native->OMSetRenderTargets(2, level_targets, nullptr);
          ID3D11ShaderResourceView* above[] = {objects.prepared_light.level_srvs[level - 1].Get(),
                                               sampled_geometry.level_srvs[level - 1].Get()};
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
        if (internal::PLANES_BUILT) {
          inputs[internal::PREPARED_VIEW + 1] = sampled_geometry.srv.Get();
          inputs[internal::RECEIVER_VIEW] = objects.prepared_geometry.srv.Get();
        }
        pass(sh ? "light_bounce_trace_sh" : "light_bounce_trace", {&objects.traced, &objects.traced_sh.direction, &objects.traced_sh.zonal},
             objects.trace.Get());
        inputs[internal::PREPARED_VIEW + 1] = objects.prepared_geometry.srv.Get();
      }
      // Under Ray Reconstruction the resolve keeps no history (Update) and passes the trace on: it stays, as a held frame
      // shows the history before it, which the rays' next trace into `traced` would write over. The denoiser is off
      // under RR (Update).
      inputs[internal::LIGHT_VIEW] = objects.traced.srv.Get();
      inputs[internal::FRAMES_VIEW] = objects.history_frames[previous_index].srv.Get();
      sh_inputs[0] = objects.traced_sh.direction.srv.Get();
      sh_inputs[1] = objects.traced_sh.zonal.srv.Get();
      pass(sh ? "light_bounce_resolve_sh" : "light_bounce_resolve",
           {&objects.history[objects.history_index], &objects.history_frames[objects.history_index], &resolved_sh.direction, &resolved_sh.zonal},
           objects.resolve.Get());
      inputs[internal::FRAMES_VIEW] = nullptr;
      // Shown: the history before this resolve, under its constants (the denoiser smooths that one again).
      if (shows_held) {
        runtime.settings.texel_centre = objects.held_texel_centre;
        runtime.settings.directional = (objects.held_sh ? 1.f : 0.f);
        upload("bounce.constants_held");
      }
      if (runtime.denoise) {
        inputs[internal::LIGHT_VIEW] = objects.history[shows_held ? previous_index : objects.history_index].srv.Get();
        inputs[internal::HISTORY_VIEW] = nullptr;
        const internal::ShTargets& smoothed_sh = (shows_held ? previous_sh : resolved_sh);
        sh_inputs = {smoothed_sh.direction.srv.Get(), smoothed_sh.zonal.srv.Get(), nullptr, nullptr};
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
    inputs[internal::LIGHT_VIEW] = nullptr;
    // The denoised bounce, but not while the last trace was a held frame's and not this frame's (the frame after it
    // before its trace, or later ones with no standard draw since): `denoised` holds the held bounce smoothed again,
    // the resolve's output is the last trace's own.
    const bool smoothed = runtime.denoise
                          && !(objects.traced_frame == objects.held_frame && objects.traced_frame != runtime.frame);
    const size_t shown_index = (shows_held ? (objects.history_index ^ 1) : objects.history_index);
    inputs[internal::HISTORY_VIEW] = (smoothed ? objects.denoised.srv.Get() : objects.history[shown_index].srv.Get());
    inputs[internal::PREPARED_VIEW] = nullptr;
    // Directional Light Bounce: the texels' trace normals (light_bounce_apply.hlsli).
    const bool shown_sh = (shows_held ? objects.held_sh : objects.sh_traced);
    inputs[internal::PREPARED_VIEW + 1] = (shown_sh ? objects.prepared_geometry.srv.Get() : nullptr);
    native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, inputs.data());
    if (objects.directional) {
      const internal::ShTargets& bounce_sh = (smoothed ? objects.denoised_sh : objects.history_sh[shown_index]);
      sh_inputs = {bounce_sh.direction.srv.Get(), bounce_sh.zonal.srv.Get(), nullptr, nullptr};
      native->PSSetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, sh_inputs.data());
    }
    native->OMSetBlendState(objects.add_blend.Get(), nullptr, 0xFFFFFFFF);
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
#if __has_include(<embed/light_bounce_step.h>)
    if (internal::step_readout && !runtime.step_done) {
      ComPtr<ID3D11Texture2D>& step_copy = objects.step_copies[runtime.frame & 1];
      const UINT tiles_wide = (light_desc.Width + internal::STEP_TILE - 1) / internal::STEP_TILE;
      const UINT tiles_high = (light_desc.Height + internal::STEP_TILE - 1) / internal::STEP_TILE;
      if (!objects.step_sums) {
        const D3D11_TEXTURE2D_DESC sums = {.Width = tiles_wide, .Height = tiles_high, .MipLevels = 1, .ArraySize = 1,
                                           .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                           .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
        if (FAILED(device->CreateTexture2D(&sums, nullptr, objects.step_sums.GetAddressOf()))
            || FAILED(device->CreateComputeShader(__light_bounce_step.data(), __light_bounce_step.size(), nullptr,
                                                  objects.step_reduce.GetAddressOf()))) {
          objects.step_sums.Reset();
        }
      }
      if (objects.step_sums && !step_copy) {
        D3D11_TEXTURE2D_DESC staging = {};
        objects.step_sums->GetDesc(&staging);
        staging.Usage = D3D11_USAGE_STAGING;
        staging.BindFlags = 0;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        device->CreateTexture2D(&staging, nullptr, step_copy.GetAddressOf());
      }
      // Each frame's views (test only): the light's, read where the game left it, and the sums'.
      ComPtr<ID3D11ShaderResourceView> light_read;
      ComPtr<ID3D11UnorderedAccessView> sums_write;
      const D3D11_SHADER_RESOURCE_VIEW_DESC light_read_desc = {.Format = light_view.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                               .Texture2D = {.MipLevels = 1}};
      if (msaa || !step_copy
          || FAILED(device->CreateShaderResourceView(light_texture.Get(), &light_read_desc, light_read.GetAddressOf()))
          || FAILED(device->CreateUnorderedAccessView(objects.step_sums.Get(), nullptr, sums_write.GetAddressOf()))) {
        renodx::utils::log::w("[Total War] Light Bounce step: no readout (", light_desc.SampleDesc.Count, " samples, bind flags ",
                              light_desc.BindFlags, ", format ", static_cast<int>(light_view.Format), ", its objects ",
                              (step_copy ? "made" : "not made"), ").");
        runtime.step_done = true;
      } else {
        // The light is the game's target: off the output stage while the compute stage reads it, then back.
        ComPtr<ID3D11ComputeShader> game_compute;
        native->CSGetShader(game_compute.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11ShaderResourceView> game_compute_view;
        native->CSGetShaderResources(0, 1, game_compute_view.GetAddressOf());
        ComPtr<ID3D11UnorderedAccessView> game_compute_write;
        native->CSGetUnorderedAccessViews(0, 1, game_compute_write.GetAddressOf());
        native->OMSetRenderTargets(0, nullptr, nullptr);
        native->CSSetShader(objects.step_reduce.Get(), nullptr, 0);
        native->CSSetShaderResources(0, 1, light_read.GetAddressOf());
        native->CSSetUnorderedAccessViews(0, 1, sums_write.GetAddressOf(), nullptr);
        native->Dispatch(tiles_wide, tiles_high, 1);
        native->CSSetShader(game_compute.Get(), nullptr, 0);
        native->CSSetShaderResources(0, 1, game_compute_view.GetAddressOf());
        native->CSSetUnorderedAccessViews(0, 1, game_compute_write.GetAddressOf(), nullptr);
        native->OMSetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(), game_depth.Get());
        // Its step logged at the first dispatch since the sums were made (a refused readout logs "no readout" alone).
        if (objects.step_copied == std::array{UINT64_MAX, UINT64_MAX}) {
          renodx::utils::log::i(std::format("[Total War] Light Bounce step: the mean of {} x {} texels (format {}) from {} x {}"
                                            " tiles' 32-bit sums added in double: step {:.3g} x the mean.",
                                            light_desc.Width, light_desc.Height, static_cast<int>(light_view.Format),
                                            tiles_wide, tiles_high, internal::STEP_RELATIVE));
        }
        native->CopyResource(step_copy.Get(), objects.step_sums.Get());
        objects.step_copied[runtime.frame & 1] = runtime.frame;
      }
    }
#endif

    native->PSSetShader(game_shader.Get(), nullptr, 0);
    native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, game_views.data());
    if (objects.directional) {
      native->PSSetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, game_sh_views.data());
    }
    native->PSSetConstantBuffers(internal::CONSTANTS_SLOT, internal::CONSTANTS_COUNT, game_constants.data());
    native->OMSetBlendState(game_blend.Get(), game_blend_factor.data(), game_sample_mask);
    return {.bypass = true};
  }
};

// Every present: the sliders and the main view's size (the display's; not looked up while it is off).
inline void Update(reshade::api::swapchain* swapchain, const Sliders& sliders) {
  reshade::api::resource_desc display = {};
  bool diffuse_light = false;
  if (sliders.strength > 0.f) {
    display = swapchain->get_device()->get_resource_desc(swapchain->get_current_back_buffer());
    // R-687's diffuse light, for ATN's A/B before any row: RENODX_TW_BOUNCE_DIFFUSE=1, read every present while the
    // Light Bounce is on, so the test hooks' env.RENODX_TW_BOUNCE_DIFFUSE switches it within one run.
    std::array<char, 2> diffuse_switch = {};
    diffuse_light = GetEnvironmentVariableA("RENODX_TW_BOUNCE_DIFFUSE", diffuse_switch.data(),
                                            static_cast<DWORD>(diffuse_switch.size())) == 1
                    && diffuse_switch[0] == '1';
  }
  const bool temporal = (sliders.temporal != 0.f);
  // Under Ray Reconstruction none of our history (and so no Checkerboard, which keeps half the texels from it): RR takes
  // the raw bounce, its noise new each frame, and denoises it in its one pass [NV: DLSS-RR Integration Guide 3.5
  // Sampling and Noise: independent samples, no checkerboard rendering, RR "allows turning off other denoising passes"];
  // R-2015 measured raw against the 0.95 history under RR: raw better on still noise, bias and edges, the same in a pan
  // (ATN 12-18 Q11).
  const bool keeps_history = temporal && !dlaa_bridge::bridge.reconstructing;
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.settings = {
      .strength = sliders.strength,
      .radius = sliders.radius,
      .thickness = sliders.thickness,
      .steps = 8.f * internal::PowerOfTwo(sliders.quality, 5.f),
      .slices = internal::PowerOfTwo(sliders.directions, 4.f),
      // Effects at Output Resolution: the render scale's steps of 2 off the divisor (the detail of 100%).
      .scale = internal::PowerOfTwo(sliders.resolution - frame_history::EffectSteps(), 3.f),
      .history = (keeps_history ? internal::HISTORY_SHARE : 0.f),
      .frame = (temporal ? static_cast<float>(internal::runtime.frame % 64) : 0.f),
      .bounces = std::clamp(sliders.multi_bounce, 0.f, 1.f),
      .checkerboard = ((keeps_history && sliders.checkerboard != 0.f) ? 1.f : 0.f),
      .backface = ((sliders.backface != 0.f) ? 1.f : 0.f),
      .auto_thickness = ((sliders.auto_thickness != 0.f) ? 1.f : 0.f),
      .transport = internal::DIRECTIONAL_TRANSPORT,
      .diffuse_light = (diffuse_light ? 1.f : 0.f),
  };
  internal::runtime.display_width = display.texture.width;
  internal::runtime.display_height = display.texture.height;
  internal::runtime.apply_per_pixel = (sliders.msaa_pixel != 0.f);
  internal::runtime.directional = internal::DIRECTIONAL_BUILT && (sliders.directional != 0.f);
  // Ray Reconstruction or NRD denoises it: one denoiser a signal (src: RRG 3.5, "turn off other denoisers"; NRD the same
  // rule). NRD's: the bounce's resolve over frames stays, its texels are coarser.
  internal::runtime.denoise = (sliders.denoise != 0.f) && !dlaa_bridge::bridge.reconstructing && !dlaa_bridge::bridge.nrd_bounce;
  // The readout (step_readout): the frame before's tile sums (done on the GPU by now) added in double over its texels
  // into the ring; STEP_AFTER frames after a held one, its window logged (9 digits: finer than STEP_RELATIVE).
  if (auto& objects = internal::runtime.objects; internal::step_readout && !internal::runtime.step_done && objects.device) {
    auto& runtime = internal::runtime;
    const uint64_t frame = runtime.frame - 1;
    if (runtime.step_held == UINT64_MAX && objects.held_frame != UINT64_MAX && objects.held_frame != runtime.step_logged_held) {
      runtime.step_held = objects.held_frame;
    }
    ID3D11Texture2D* step_copy = objects.step_copies[frame & 1].Get();
    ComPtr<ID3D11DeviceContext> immediate;
    objects.device->GetImmediateContext(immediate.GetAddressOf());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (step_copy != nullptr && objects.step_copied[frame & 1] == frame
        && SUCCEEDED(immediate->Map(step_copy, 0, D3D11_MAP_READ, 0, &mapped))) {
      D3D11_TEXTURE2D_DESC sums = {};
      step_copy->GetDesc(&sums);
      std::array<double, 3> mean = {};
      for (UINT y = 0; y < sums.Height; ++y) {
        const auto* row = static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch);
        for (UINT x = 0; x < sums.Width; ++x) {
          std::array<float, 4> tile = {};
          std::memcpy(tile.data(), row + (static_cast<size_t>(x) * sizeof(tile)), sizeof(tile));
          for (size_t channel = 0; channel < mean.size(); ++channel) {
            mean[channel] += tile[channel];
          }
        }
      }
      immediate->Unmap(step_copy, 0);
      const double texels = static_cast<double>(objects.light_desc.Width) * static_cast<double>(objects.light_desc.Height);
      for (double& channel : mean) {
        channel /= texels;
      }
      runtime.step_means[frame % internal::STEP_RING] = {
          .frame = frame,
          .mean = mean,
          .held = (frame == objects.held_frame || frame == runtime.step_held),
      };
    }
    if (runtime.step_held != UINT64_MAX && frame >= runtime.step_held + internal::STEP_AFTER) {
      renodx::utils::log::i("[Total War] Light Bounce step: window ", runtime.step_windows + 1, ", held frame ", runtime.step_held, ".");
      for (uint64_t at = runtime.step_held - internal::STEP_BEFORE; at <= runtime.step_held + internal::STEP_AFTER; ++at) {
        if (const internal::StepMean& step = runtime.step_means[at % internal::STEP_RING]; step.frame == at) {
          renodx::utils::log::i(std::format("[Total War] Light Bounce step: {} {:.9g} {:.9g} {:.9g} held {}",
                                            static_cast<int64_t>(at - runtime.step_held), step.mean[0], step.mean[1],
                                            step.mean[2], step.held ? 1 : 0));
        }
      }
      runtime.step_logged_held = runtime.step_held;
      runtime.step_held = UINT64_MAX;
      if (++runtime.step_windows == internal::STEP_WINDOWS) {
        runtime.step_done = true;
        objects.step_sums.Reset();
        objects.step_reduce.Reset();
        objects.step_copies = {};
      }
    }
  }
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
// screen-space search's resolution and Checkerboard made the rays' light coarse and noisy). Traced by `paths`: no
// Multi-Bounce (its row hidden), the paths' own bounces and SHaRC carry the light further, as RTXPT's path tracer
// (Rtxpt/SampleUI.h:225 BounceCount) with no feedback of last frame's bounce. `per_pixel`: a texel a render pixel
// whatever `resolution` says (rt_core.hpp rt_scene::RayTracedLightBouncePerPixel).
inline void SetRayTraced(bool on, float resolution, bool paths, bool per_pixel) {
  if (!on) return;
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.settings.scale =
      internal::PowerOfTwo((per_pixel ? 0.f : (resolution - frame_history::EffectSteps())), 3.f);
  internal::runtime.settings.checkerboard = 0.f;
  if (paths) {
    internal::runtime.settings.bounces = 0.f;
  }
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
