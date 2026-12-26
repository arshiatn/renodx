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
#include <bit>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>

#include "../../utils/command_action.hpp"
#include "./dlaa_helper/camera_rows.hpp"

// What the addon's passes (light_bounce.hpp, ao_pass.hpp) keep from frame to frame: textures they draw into and read
// back, and a copy of the camera constants for the next frame's reprojection; and the game's draw issued again.
namespace twattila::frame_history {

using Microsoft::WRL::ComPtr;

// A depth buffer's format: its typeless group (a copy's format) and the format that reads its depth; unknown: neither.
inline std::pair<DXGI_FORMAT, DXGI_FORMAT> DepthFormats(DXGI_FORMAT format) {
  switch (format) {
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
      return {DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_R24_UNORM_X8_TYPELESS};
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT:
      return {DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_FLOAT};
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
      return {DXGI_FORMAT_R32G8X24_TYPELESS, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS};
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_D16_UNORM:
      return {DXGI_FORMAT_R16_TYPELESS, DXGI_FORMAT_R16_UNORM};
    default:
      return {DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN};
  }
}

// A texture the passes draw into and then read.
struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11ShaderResourceView> srv;
};

inline bool MakeTarget(ID3D11Device* device, UINT width, UINT height, DXGI_FORMAT format, Target* target) {
  *target = {};
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
  };
  return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, target->texture.GetAddressOf()))
         && SUCCEEDED(device->CreateRenderTargetView(target->texture.Get(), nullptr, target->rtv.GetAddressOf()))
         && SUCCEEDED(device->CreateShaderResourceView(target->texture.Get(), nullptr, target->srv.GetAddressOf()));
}

// The 3D image's size when DLSS draws it below the display's (anti_aliasing.hpp sets it every present; 0: not scaled):
// the passes that work on the game's screen-size textures keep to their top-left corner of that size.
inline std::atomic<uint32_t> render_width = 0;
inline std::atomic<uint32_t> render_height = 0;

// Effects at Output Resolution (anti_aliasing.hpp sets it every present): DLSS's render share while it draws below 100%
// with the option on, else 1. The effects' own resolutions follow it (their divisors x it), so they keep the detail
// they have at 100%.
inline std::atomic<float> effect_share = 1.f;
// Frames left of the campaign map: its border, shroud and sea draws set it (Attila's addon), each present takes one.
inline std::atomic<uint32_t> campaign_frames = 0;
// The game's rt_scene::Host::campaign_metre and campaign_figure_metre (its installs set them): a metre in the campaign
// map's world units, for the map's things and for the people and animals on it.
inline std::atomic<float> campaign_metre = 1.f;
inline std::atomic<float> campaign_figure_metre = 1.f;

// The motion shaders' word for the frame's world (motion.hlsli PlacementScale): the campaign map's units in a metre (`metre`: one
// of the two above), a float's bits; 0: a battle.
inline uint32_t PlacementWord(const std::atomic<float>& metre) {
  return (campaign_frames.load(std::memory_order_relaxed) != 0 ? std::bit_cast<uint32_t>(metre.load(std::memory_order_relaxed)) : 0u);
}

// The steps of 2 between full and `effect_share` (nearest; 0 at 1): what a divisor of 2^n drops by; `dimensions` 2 for
// counts per area (the reflections' rays: Half, Quarter).
inline float EffectSteps(float dimensions = 1.f) {
  return std::round(dimensions * std::log2(1.f / std::clamp(effect_share.load(std::memory_order_relaxed), 0.009998664f, 1.f)));
}

// The render size for a display of `width` x `height` at `scale`: a whole number of the display's aspect units (width
// and height over their gcd: 16 x 9 at 3840 x 2160), so the render aspect is exactly the display's. The games' motion
// vectors take their aspect from the viewport: with each length rounded (custom 99%: 3802 x 2138) static pixels got up
// to 0.6 px of motion toward the screen edges, a flicker (ATN, Shogun 2 v15). Displays without fine units (gcd below
// 40) round each length.
inline std::array<uint32_t, 2> AspectSize(uint32_t width, uint32_t height, float scale) {
  const uint32_t units = std::gcd(width, height);
  if (units < 40) {
    return {std::max(1u, static_cast<uint32_t>(std::lround(static_cast<float>(width) * scale))),
            std::max(1u, static_cast<uint32_t>(std::lround(static_cast<float>(height) * scale)))};
  }
  const uint32_t count = std::clamp(static_cast<uint32_t>(std::lround(static_cast<float>(units) * scale)), 1u, units);
  return {width / units * count, height / units * count};
}

// A scale nearest `scale` for a game that truncates or rounds up its own sizes: a whole number of aspect units (AspectSize's) over
// the units, where width x scale and height x scale are whole in float32, so both ways give one size. Not all counts have such a
// float (4 of 240 at 4K): the next that has. Displays without fine units: `scale` itself.
inline float AspectScale(uint32_t width, uint32_t height, float scale) {
  const uint32_t units = std::gcd(width, height);
  if (units < 40) return scale;
  const auto whole = [](float value) { return value == std::floor(value); };
  for (uint32_t count = std::clamp(static_cast<uint32_t>(std::lround(static_cast<float>(units) * scale)), 1u, units); count <= units; ++count) {
    const float exact = static_cast<float>(count) / static_cast<float>(units);
    if (whole(static_cast<float>(width) * exact) && whole(static_cast<float>(height) * exact)) return exact;
  }
  return 1.f;
}

// The Halton sequence's value `index` (from 1) in `base`, 0 to 1: the jitter patterns' (2, 3).
inline float Halton(uint32_t index, uint32_t base) {
  float result = 0.f;
  float fraction = 1.f / static_cast<float>(base);
  for (; index > 0; index /= base, fraction /= static_cast<float>(base)) {
    result += fraction * static_cast<float>(index % base);
  }
  return result;
}

// How many jitter positions an upscaler's pattern has before it repeats: 8 x the display's pixels per render pixel
// (NVIDIA: DLSS Programming Guide 310.9.16 3.7.1.1; AMD's and Intel's the same), at least 8, with Ray Reconstruction at
// least 32 (DLSS-RR Integration Guide 3.6). Rounded to the nearest: NVIDIA's table has 72 for Ultra Performance and 18
// for Quality, where its own sizes (1280 x 720 of 3840 x 2160, 2560 x 1440) can sit a hair off the ratio.
inline uint32_t JitterPhases(const std::array<uint32_t, 2>& display, const std::array<uint32_t, 2>& render, bool reconstruct) {
  const double pixels = static_cast<double>(display[0]) * display[1] / (static_cast<double>(render[0]) * render[1]);
  return std::max(reconstruct ? 32u : 8u, static_cast<uint32_t>(std::lround(8. * pixels)));
}

// The main view's tone mapper drew this frame (anti_aliasing.hpp; false at each present): later draws are other views'
// (the battle portrait's 3D, the campaign's small views).
inline std::atomic_bool tonemapped = false;

// A sun light draw is the main view's: before its tone mapper, at the render size with DLSS (the display's at 100%).
// Without the anti-aliasing module running, every draw is.
inline bool MainViewport(ID3D11DeviceContext* context) {
  if (tonemapped.load(std::memory_order_relaxed)) return false;
  const uint32_t width = render_width.load(std::memory_order_relaxed);
  if (width == 0) return true;
  D3D11_VIEWPORT viewport = {};
  UINT count = 1;
  context->RSGetViewports(&count, &viewport);
  return count != 0 && viewport.Width == static_cast<float>(width)
         && viewport.Height == static_cast<float>(render_height.load(std::memory_order_relaxed));
}

// That view's draw, or a pass over it at half its size (the reflections' at the game's lower step: its g_buffers_scale).
inline bool MainOrHalfViewport(ID3D11DeviceContext* context) {
  if (MainViewport(context)) return true;
  if (tonemapped.load(std::memory_order_relaxed)) return false;
  D3D11_VIEWPORT viewport = {};
  UINT count = 1;
  context->RSGetViewports(&count, &viewport);
  return count != 0 && std::abs((viewport.Width * 2.f) - static_cast<float>(render_width.load(std::memory_order_relaxed))) <= 2.f
         && std::abs((viewport.Height * 2.f) - static_cast<float>(render_height.load(std::memory_order_relaxed))) <= 2.f;
}

// This frame's 3D size for a display of `width` x `height`.
inline std::array<UINT, 2> RenderSize(UINT width, UINT height) {
  const uint32_t scaled_width = render_width.load(std::memory_order_relaxed);
  const uint32_t scaled_height = render_height.load(std::memory_order_relaxed);
  if (scaled_width == 0 || scaled_width > width || scaled_height == 0 || scaled_height > height) return {width, height};
  return {scaled_width, scaled_height};
}

// Rows with a camera's jitter in them (`jitter_clip`: clip x / y per w), added in float32 as the hosts upload them: those the
// frame was drawn with.
inline std::array<float, 16> JitteredRows(std::array<float, 16> rows, std::span<const float, 2> jitter_clip) {
  for (size_t component = 0; component < 4; ++component) {
    rows[component] += jitter_clip[0] * rows[12 + component];
    rows[4 + component] += jitter_clip[1] * rows[12 + component];
  }
  return rows;
}

// A matrix's inverse (the registers hold the transposes: their inverse is the inverse's transpose); null: it has none.
// In doubles: a view-projection's rows hold the map's coordinates, and float32 cofactors of them cancel.
inline std::optional<std::array<double, 16>> Inverse(std::span<const double, 16> m) {
  std::array<double, 16> inverse;
  inverse[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
  inverse[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
  inverse[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
  inverse[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
  inverse[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
  inverse[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
  inverse[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
  inverse[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
  inverse[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
  inverse[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
  inverse[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
  inverse[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
  inverse[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
  inverse[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
  inverse[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
  inverse[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
  const double determinant = m[0] * inverse[0] + m[1] * inverse[4] + m[2] * inverse[8] + m[3] * inverse[12];
  if (determinant == 0.) return std::nullopt;
  for (double& element : inverse) {
    element /= determinant;
  }
  return inverse;
}

// The rows a frame was drawn with (`camera`'s with its jitter: JitteredRows) for places from its eye, in doubles. Their
// inverse is a clip position's way back to the world as an offset from there [NV: Streamline sl_matrix_helpers.h:154-170,
// :206-213, clip to view to the camera-centred world; RTXDI FullSample GBufferHelpers.hlsli:101-113, clip to view, then the
// view's rotation and the camera's place last].
// [OURS: one inverse, in doubles, of the game's product instead of NVIDIA's two parts: the product draws the depth and was
// rounded on its own. Measured at five cameras: the two parts' way is 0.4 to 5 mm off along the view, this one 0.03.]
// `Camera`: anti_aliasing.hpp's or rt_core.hpp's.
template <typename Camera>
std::array<double, 16> UploadedRowsFromEye(const Camera& camera) {
  return RowsFromEye(JitteredRows(camera.view_projection, camera.jitter_clip), camera.position);
}

// Matrices made in doubles, as the shaders take them.
inline std::array<float, 16> Stored(const std::array<double, 16>& matrix) {
  std::array<float, 16> elements;
  std::ranges::transform(matrix, elements.begin(), [](double element) { return static_cast<float>(element); });
  return elements;
}

// anti_aliasing.hpp HistoryCamerasNow's.
struct HistoryCameras {
  std::array<float, 16> view_projection = {};
  std::array<float, 16> previous_view_projection = {};
  std::array<float, 16> inverse_view_projection = {};
  std::array<float, 16> previous_uploaded = {};
  std::array<float, 3> previous_eye = {};
  std::array<float, 2> jitter = {};  // this frame's, clip x / y per w (y up), of the uploaded rows; the first two cameras are without it
  std::array<float, 2> previous_jitter = {};
};

// What a history of the main view reads at its pass after NoteMainCamera (ao_pass.hpp's AO draw, ssr_hiz.hpp's resolve), in
// one look: the cameras above, whether the camera jitters this frame, and the frame (object_motion::Target's).
struct HistoryNow {
  std::optional<HistoryCameras> cameras;
  bool jittered = false;
  uint64_t frame = 0;
};

// Where what moves on its own was last frame, for a history of the main view (light_bounce.hpp SetOwnMotion): object_motion.hpp's
// three targets (null: nothing does), whose motion is without the jitter, and what that lacks to a place in the last frame's picture:
// its jitter less this frame's (HistoryCameras' two).
struct OwnMotion {
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> views;
  std::array<float, 2> jitter_change = {};
};

// A run of bytes of a game's camera constants at their place in Attila's camera_VS_PS (c0-c29), for the games whose
// layout differs (Warhammer III).
struct CameraRun {
  UINT destination = 0;
  UINT source = 0;
  UINT bytes = 0;
};

// The camera constants in Attila's layout for the addon's shaders: `camera` itself without `runs`, else its runs copied
// into `*remapped` (made once).
inline ID3D11Buffer* AttilaCamera(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Buffer* camera,
                                  std::span<const CameraRun> runs, ComPtr<ID3D11Buffer>* remapped) {
  if (runs.empty() || camera == nullptr) return camera;
  if (!*remapped) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 30 * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device->CreateBuffer(&desc, nullptr, remapped->GetAddressOf()))) return camera;
  }
  for (const CameraRun& run : runs) {
    const D3D11_BOX box = {.left = run.source, .top = 0, .front = 0, .right = run.source + run.bytes, .bottom = 1, .back = 1};
    context->CopySubresourceRegion(remapped->Get(), 0, run.destination, 0, 0, camera, 0, &box);
  }
  return remapped->Get();
}

// `camera` (the game's camera constants) copied into `*previous`, made again when its size changes: the camera of
// this frame for the next one.
inline void KeepCamera(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Buffer* camera,
                       ComPtr<ID3D11Buffer>* previous) {
  D3D11_BUFFER_DESC camera_desc = {};
  camera->GetDesc(&camera_desc);
  D3D11_BUFFER_DESC previous_desc = {};
  if (*previous) (*previous)->GetDesc(&previous_desc);
  if (previous_desc.ByteWidth != camera_desc.ByteWidth) {
    const D3D11_BUFFER_DESC copy_desc = {
        .ByteWidth = camera_desc.ByteWidth,
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    previous->Reset();
    device->CreateBuffer(&copy_desc, nullptr, previous->GetAddressOf());
  }
  if (*previous) context->CopyResource(previous->Get(), camera);
}

// Draws again what the game's command drew, with what is bound now.
template <typename Arguments>
void DrawAgain(ID3D11DeviceContext* context, const Arguments& arguments) {
  if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>) {
    context->DrawInstanced(arguments.vertex_count, arguments.instance_count, arguments.first_vertex, arguments.first_instance);
  } else {
    context->DrawIndexedInstanced(arguments.index_count, arguments.instance_count, arguments.first_index,
                                  arguments.vertex_offset, arguments.first_instance);
  }
}

}  // namespace twattila::frame_history
