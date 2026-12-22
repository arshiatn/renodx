/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Late light (R-2409): what the game draws over the finished sun light, its battle water first, takes the sun's shadow that falls
// on its own surface, not the one of the ground behind it. Attila 64 under Ray-Traced Shadows Only.
//
// NVIDIA's order: the opaque picture is lit first, then the see-through surface from its own surface of the same frame, its light
// put on the finished colour (RTXDI FullSample SceneRenderer.cpp:1144-1145, :1632-1643, GlassPass.hlsl:296-312; NRD-Sample 6fac9cc
// NRDSample.cpp:4189 "Composition", then :4220-4221 "Trace transparent"; Remix lights water set to opaque as a solid surface of the frame).
// Here, between the game's first such draw and the first reader of its light buffer:
// 1. The game's draw runs with t49 / t50 null: the surface fully lit in the light buffer.
// 2. Right after it the same draw with t49 = 1 in the shader's whole-light build: the surface in full shadow, into `dark`.
//    [OURS] NVIDIA shades such a surface in the ray pass; the game's water is its own D3D11 pixel shader, whose inputs stand at
//    that draw alone and which can not trace. Its light is A + visibility x B, so the two draws hold all of it.
// 3. The same draw with our geometry and pixel shader: the surface's depth and its triangle's normal, for the helper.
// 4. At the first copy of the depth or the light, bind of other targets, or reader of the light: the helper's request (the
//    rays from that surface), then one full-screen pass mixes lit and dark by its visibility, written whole from a copy of the
//    light, as NVIDIA writes a see-through surface's colour (GlassPass.hlsl:300-312).
// The host's functions (Install) carry what the add-on's other modules know; a frame that misses one condition is today's.

#pragma once

#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <cstdint>
#include <format>
#include <iterator>
#include <limits>
#include <map>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/state.hpp"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#include "./late_surface_plane_gs.h"
#include "./late_surface_river_gs.h"
#include "./particle_history.hpp"

namespace twattila::late_light {

using Microsoft::WRL::ComPtr;

// The bridge's textures of the late request, all of one size, the display's (below 100% the view is their top-left corner).
struct Textures {
  ID3D11RenderTargetView* depth_target = nullptr;  // R32_FLOAT, SV_Position.z
  ID3D11ShaderResourceView* depth = nullptr;
  ID3D11RenderTargetView* surface_target = nullptr;  // R16G16B16A16_SNORM: the triangle's normal toward the camera, w 1 (0: none)
  ID3D11ShaderResourceView* surface = nullptr;
  ID3D11ShaderResourceView* visibility = nullptr;  // R8_UNORM: the sun that arrives (1: all)
  ID3D11ShaderResourceView* tint = nullptr;        // R8G8B8A8_UNORM: rgb 1 - the light's filter, a 1: traced in this request
  ID3D11UnorderedAccessView* tint_target = nullptr;
  UINT width = 0;
  UINT height = 0;
};

// What the add-on knows of the frame, asked at each late draw and once at the resolve.
struct Frame {
  uint64_t number = 0;
  bool shadows_only = false;                      // Ray-Traced Shadows Only, on
  bool traced = false;                            // the rays' visibilities are this frame's
  bool occluded = false;                          // `occlusion` was made in this frame
  ID3D11ShaderResourceView* occlusion = nullptr;  // what the forward passes read at t49
  ID3D11ShaderResourceView* tint = nullptr;       // and at t50 (Coloured Shadows; null: none)
  std::array<UINT, 2> render_size = {};
  std::array<float, 3> camera = {};
  Textures textures;
};

struct Host {
  Frame (*frame)() = nullptr;
  // The whole-light build of a late pixel shader (the game's hash): the bytes the add-on gives the game, with the shadow on the
  // whole of the sun's light and without our Water Caustics (t51). Those are sun light too, so they fade in the water's own shadow:
  // sun light x visibility, as NVIDIA's (Remix integrator_direct.slangh:234-237). Empty: none, the draw is today's.
  std::span<const uint8_t> (*whole_light)(uint32_t pixel_shader) = nullptr;
  // Before a write into the bridge's textures: the game's GPU waits for a request whose answer it let go.
  void (*before_shared_writes)(ID3D11DeviceContext* native) = nullptr;
  // The late request with what it needs first (under NRD the late surfaces' motion and guides). False: no answer in this frame.
  bool (*trace)(ID3D11DeviceContext* native) = nullptr;
};

// What ended the late draws of a frame.
enum class Trigger : uint8_t { NONE,
                               COPY,
                               BIND,
                               READER };

// One frame's, for the frame trace's marks and the test.
struct Report {
  uint64_t frame = UINT64_MAX;
  uint32_t draws = 0;         // taken
  uint32_t second_group = 0;  // after the resolve: today's
  uint32_t other_blend = 0;   // with another blending than the frame's first: today's
  bool blended = false;
  Trigger trigger = Trigger::NONE;
  bool answered = false;
};

namespace internal {

constexpr UINT LIGHT_TARGET = 3;     // the light buffer's among the late draws' targets
constexpr UINT OCCLUSION_SLOT = 49;  // screen_space_shadows' MASK_SLOT, with TINT_SLOT after it
constexpr UINT COMBINE_VIEWS_SLOT = 47;
constexpr UINT CONSTANTS_SLOT = particle_history::CONSTANTS_SLOT;

// The game's vertex shaders of the late draws and the geometry shader that fits their output.
struct LateVertexShader {
  uint32_t hash = 0;
  bool plane = false;
};
// The Dawnless Days ships the river's two under hashes of its own (the same code).
constexpr std::array<LateVertexShader, 6> VERTEX_SHADERS = {{{.hash = 0x07E1944B}, {.hash = 0xBD34B0B5}, {.hash = 0xFDFED764}, {.hash = 0xBDB7090D}, {.hash = 0xAFFFF9EC, .plane = true}, {.hash = 0x50CBD3EA, .plane = true}}};
// The battle's plane (Water Quality Ultra) and its river.
constexpr std::array<uint32_t, 2> PIXEL_SHADERS = {0xC9FBACCB, 0x2E9F5935};

// late_light.hlsli's.
struct Constants {
  std::array<float, 3> camera = {};
  uint32_t blended = 0;
};

struct Objects {
  ComPtr<ID3D11Device> device;
  UINT width = 0;
  UINT height = 0;
  bool refused = false;  // not all made for this device and size
  frame_history::Target dark;
  frame_history::Target all_shadow;
  frame_history::Target light_copy;  // the light buffer as the mix reads it
  ComPtr<ID3D11GeometryShader> river_surface;
  ComPtr<ID3D11GeometryShader> plane_surface;
  ComPtr<ID3D11PixelShader> surface;
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> combine;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11DepthStencilState> same_depth;  // EQUAL, nothing written
  ComPtr<ID3D11DepthStencilState> no_depth;
  ComPtr<ID3D11RasterizerState> rasterizer;
  std::map<uint32_t, ComPtr<ID3D11PixelShader>> whole_light;  // by the game's hash; null: refused
  // The game's depth as the mix reads it: a view of its own texture, or of a copy where that one takes no view.
  ComPtr<ID3D11Resource> depth_source;
  ComPtr<ID3D11Texture2D> depth_copy;
  ComPtr<ID3D11ShaderResourceView> depth_view;
};

// The frame's late draws until their light is mixed: the game's targets, held no longer than that.
struct Pending {
  uint64_t frame = UINT64_MAX;
  ComPtr<ID3D11Resource> light;
  ComPtr<ID3D11RenderTargetView> light_target;
  ComPtr<ID3D11Resource> depth;
};

// The draw between the callback and its post callback.
struct Drawn {
  ID3D11DeviceContext* native = nullptr;
  uint32_t pixel_shader = 0;
  bool plane = false;
  std::array<ID3D11RenderTargetView*, 2> surface_targets = {};   // the bridge's late depth and surface
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> shadow_views;  // t49 and t50 as they were bound
};

static Host host;
static bool enabled = true;
static Objects objects;
static Pending pending;
static Drawn drawn;
static Report report;
static uint64_t resolved_frame = UINT64_MAX;
static bool unresolved_logged = false;
static std::atomic_bool waiting = false;

// Before a late draw: whether it is taken. All is asked before anything is bound; not taken, the draw is exactly today's.
inline bool BeforeDraw(ID3D11DeviceContext* native, uint32_t pixel_shader, uint32_t vertex_shader) {
  if (!enabled) return false;
  if (frame_history::campaign_frames.load(std::memory_order_relaxed) != 0) return false;
  if (!frame_history::MainViewport(native)) return false;
  const Frame frame = host.frame();
  if (!frame.shadows_only) return false;
  if (!frame.traced) return false;
  if (!frame.occluded) return false;
  const Textures& textures = frame.textures;
  if (textures.depth_target == nullptr || textures.surface_target == nullptr || textures.visibility == nullptr || textures.tint_target == nullptr) return false;
  const auto known = std::ranges::find(VERTEX_SHADERS, vertex_shader, &LateVertexShader::hash);
  if (known == VERTEX_SHADERS.end()) return false;
  if (report.frame != frame.number) report = {.frame = frame.number};
  if (resolved_frame == frame.number) {
    ++report.second_group;
    if (frame_trace::Tracing()) frame_trace::Mark("late light: a draw after its mix, left as it was");
    return false;
  }
  // The dark and surface draws find this draw by its own depth: without a depth write the lit water would stay as it is.
  ComPtr<ID3D11DepthStencilState> depth_state;
  native->OMGetDepthStencilState(depth_state.GetAddressOf(), nullptr);
  D3D11_DEPTH_STENCIL_DESC depth_state_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL};
  if (depth_state) depth_state->GetDesc(&depth_state_desc);
  if (depth_state_desc.DepthEnable == FALSE || depth_state_desc.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ALL) return false;

  std::array<ComPtr<ID3D11RenderTargetView>, LIGHT_TARGET + 1> targets;
  ComPtr<ID3D11DepthStencilView> depth_target;
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets[0].GetAddressOf(), depth_target.GetAddressOf());
  const auto& light_target = targets[LIGHT_TARGET];
  if (!light_target || !depth_target) return false;
  ComPtr<ID3D11Resource> light;
  ComPtr<ID3D11Resource> depth;
  light_target->GetResource(light.GetAddressOf());
  depth_target->GetResource(depth.GetAddressOf());
  ComPtr<ID3D11Texture2D> light_texture;
  ComPtr<ID3D11Texture2D> depth_texture;
  if (FAILED(light.As(&light_texture)) || FAILED(depth.As(&depth_texture))) return false;
  D3D11_TEXTURE2D_DESC light_desc = {};
  D3D11_TEXTURE2D_DESC depth_desc = {};
  light_texture->GetDesc(&light_desc);
  depth_texture->GetDesc(&depth_desc);
  if (light_desc.Format != DXGI_FORMAT_R11G11B10_FLOAT) return false;
  if (light_desc.SampleDesc.Count != 1) return false;
  // Never against the render size: below 100% the view is the targets' top-left corner.
  if (light_desc.Width != depth_desc.Width || light_desc.Height != depth_desc.Height) return false;
  if (light_desc.Width != textures.width || light_desc.Height != textures.height) return false;

  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (objects.device != device || objects.width != light_desc.Width || objects.height != light_desc.Height) {
    objects = {.device = device, .width = light_desc.Width, .height = light_desc.Height};
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_DEPTH_STENCIL_DESC same_depth = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_EQUAL};
    const D3D11_DEPTH_STENCIL_DESC no_depth = {.DepthEnable = FALSE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_ALWAYS};
    const D3D11_RASTERIZER_DESC rasterizer = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    objects.refused =
        !frame_history::MakeTarget(device.Get(), light_desc.Width, light_desc.Height, DXGI_FORMAT_R11G11B10_FLOAT, &objects.dark)
        || !frame_history::MakeTarget(device.Get(), light_desc.Width, light_desc.Height, DXGI_FORMAT_R11G11B10_FLOAT, &objects.light_copy)
        || !frame_history::MakeTarget(device.Get(), light_desc.Width, light_desc.Height, DXGI_FORMAT_R8_UNORM, &objects.all_shadow)
        || FAILED(device->CreateGeometryShader(__late_surface_river_gs, std::size(__late_surface_river_gs), nullptr, objects.river_surface.GetAddressOf()))
        || FAILED(device->CreateGeometryShader(__late_surface_plane_gs, std::size(__late_surface_plane_gs), nullptr, objects.plane_surface.GetAddressOf()))
        || FAILED(device->CreatePixelShader(__late_surface.data(), __late_surface.size(), nullptr, objects.surface.GetAddressOf()))
        || FAILED(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr, objects.full_screen.GetAddressOf()))
        || FAILED(device->CreatePixelShader(__late_combine.data(), __late_combine.size(), nullptr, objects.combine.GetAddressOf()))
        || FAILED(device->CreateBuffer(&constants_desc, nullptr, objects.constants.GetAddressOf()))
        || FAILED(device->CreateDepthStencilState(&same_depth, objects.same_depth.GetAddressOf()))
        || FAILED(device->CreateDepthStencilState(&no_depth, objects.no_depth.GetAddressOf()))
        || FAILED(device->CreateRasterizerState(&rasterizer, objects.rasterizer.GetAddressOf()));
    if (objects.refused) {
      renodx::utils::log::e("[Total War] Late light: its textures or shaders could not be made at ", light_desc.Width, " x ", light_desc.Height,
                            ": the water keeps the shadow of the ground under it.");
      return false;
    }
    constexpr std::array<float, 4> ALL_SHADOW = {1.f, 1.f, 1.f, 1.f};
    native->ClearRenderTargetView(objects.all_shadow.rtv.Get(), ALL_SHADOW.data());
  }
  if (objects.refused) return false;
  const auto [whole_light, added] = objects.whole_light.try_emplace(pixel_shader);
  if (added) {
    const std::span<const uint8_t> code = host.whole_light(pixel_shader);
    if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, whole_light->second.GetAddressOf()))) {
      renodx::utils::log::e(std::format("[Total War] Late light: no build of shader {:08X} with the shadow on the whole light: it stays as it was.", pixel_shader));
    }
  }
  if (!whole_light->second) return false;
  if (objects.depth_source != depth) {
    objects.depth_source = depth;
    objects.depth_copy.Reset();
    objects.depth_view.Reset();
    const auto [copy_format, read_format] = frame_history::DepthFormats(depth_desc.Format);
    if ((depth_desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0) {
      depth_desc.Format = copy_format;
      depth_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      depth_desc.MiscFlags = 0;
      device->CreateTexture2D(&depth_desc, nullptr, objects.depth_copy.GetAddressOf());
      depth_texture = objects.depth_copy;
    }
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = read_format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    if (!depth_texture || FAILED(device->CreateShaderResourceView(depth_texture.Get(), &view_desc, objects.depth_view.GetAddressOf()))) {
      renodx::utils::log::e("[Total War] Late light: the depth (format ", static_cast<int>(depth_desc.Format), ") can not be read: the water keeps the shadow of the ground under it.");
    }
  }
  if (!objects.depth_view) return false;

  // Without independent blending the first target's rules are all targets'.
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
  D3D11_BLEND_DESC blend_desc = {};
  if (blend) blend->GetDesc(&blend_desc);
  const bool blended = blend_desc.RenderTarget[blend_desc.IndependentBlendEnable != FALSE ? LIGHT_TARGET : 0].BlendEnable != FALSE;
  if (pending.frame != frame.number) {
    pending = {.frame = frame.number, .light = light, .light_target = light_target, .depth = depth};
    report.blended = blended;
    host.before_shared_writes(native);
    constexpr std::array<float, 4> NONE = {};
    native->ClearRenderTargetView(textures.surface_target, NONE.data());
    if (blended) {
      // Lit and dark are then both the blend over the same light, the one before this draw.
      native->CopyResource(objects.dark.texture.Get(), light.Get());
    } else {
      constexpr float FARTHEST = std::numeric_limits<float>::infinity();
      constexpr std::array<float, 4> NOT_DRAWN = {FARTHEST, FARTHEST, FARTHEST, FARTHEST};
      native->ClearRenderTargetView(objects.dark.rtv.Get(), NOT_DRAWN.data());
    }
    const Constants constants = {.camera = frame.camera, .blended = blended ? 1u : 0u};
    native->UpdateSubresource(objects.constants.Get(), 0, nullptr, &constants, 0, 0);
    waiting.store(true, std::memory_order_relaxed);
  } else if (report.blended != blended) {
    // `dark` began for the other kind.
    ++report.other_blend;
    return false;
  }
  ++report.draws;
  drawn = {.native = native, .pixel_shader = pixel_shader, .plane = known->plane, .surface_targets = {textures.depth_target, textures.surface_target}};
  native->PSGetShaderResources(OCCLUSION_SLOT, static_cast<UINT>(drawn.shadow_views.size()), drawn.shadow_views[0].GetAddressOf());
  constexpr std::array<ID3D11ShaderResourceView*, 2> LIT = {};
  native->PSSetShaderResources(OCCLUSION_SLOT, static_cast<UINT>(LIT.size()), LIT.data());
  return true;
}

// After a taken draw, all that was bound for it still standing: the same draw in full shadow, then its surface.
template <typename Arguments>
inline void AfterDraw(const Arguments& arguments) {
  ID3D11DeviceContext* const native = drawn.native;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> output_views = {};
  ComPtr<ID3D11DepthStencilView> depth;
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil_reference = 0;
  ComPtr<ID3D11GeometryShader> geometry_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11Buffer> constants;
  native->OMGetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(targets.size()), targets.data(), depth.GetAddressOf(), 0,
                                                    static_cast<UINT>(output_views.size()), output_views.data());
  native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
  native->OMGetDepthStencilState(depth_state.GetAddressOf(), &stencil_reference);
  native->GSGetShader(geometry_shader.GetAddressOf(), nullptr, nullptr);
  native->PSGetShader(pixel_shader.GetAddressOf(), nullptr, nullptr);
  native->PSGetConstantBuffers(CONSTANTS_SLOT, 1, constants.GetAddressOf());

  std::array<ID3D11RenderTargetView*, LIGHT_TARGET + 1> dark_targets = {};
  dark_targets[LIGHT_TARGET] = objects.dark.rtv.Get();
  native->OMSetRenderTargets(static_cast<UINT>(dark_targets.size()), dark_targets.data(), depth.Get());
  native->OMSetDepthStencilState(objects.same_depth.Get(), 0);
  native->PSSetShader(objects.whole_light.at(drawn.pixel_shader).Get(), nullptr, 0);
  native->PSSetShaderResources(OCCLUSION_SLOT, 1, objects.all_shadow.srv.GetAddressOf());
  frame_history::DrawAgain(native, arguments);

  native->OMSetRenderTargets(static_cast<UINT>(drawn.surface_targets.size()), drawn.surface_targets.data(), depth.Get());
  native->OMSetBlendState(nullptr, nullptr, UINT_MAX);
  native->GSSetShader((drawn.plane ? objects.plane_surface : objects.river_surface).Get(), nullptr, 0);
  native->PSSetShader(objects.surface.Get(), nullptr, 0);
  native->PSSetConstantBuffers(CONSTANTS_SLOT, 1, objects.constants.GetAddressOf());
  frame_history::DrawAgain(native, arguments);

  native->PSSetConstantBuffers(CONSTANTS_SLOT, 1, constants.GetAddressOf());
  native->PSSetShader(pixel_shader.Get(), nullptr, 0);
  native->GSSetShader(geometry_shader.Get(), nullptr, 0);
  native->OMSetDepthStencilState(depth_state.Get(), stencil_reference);
  native->OMSetBlendState(blend.Get(), blend_factor.data(), sample_mask);
  const auto first_view = std::ranges::find_if(output_views, [](auto* view) { return view != nullptr; });
  if (first_view == output_views.end()) {
    native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth.Get());
  } else {
    // The views go above the targets, their counters as they were.
    const auto first = static_cast<UINT>(first_view - output_views.begin());
    std::array<UINT, D3D11_PS_CS_UAV_REGISTER_COUNT> keep_counts = {};
    keep_counts.fill(UINT_MAX);
    native->OMSetRenderTargetsAndUnorderedAccessViews(std::min<UINT>(first, static_cast<UINT>(targets.size())), targets.data(), depth.Get(), first,
                                                      static_cast<UINT>(output_views.size()) - first, output_views.data() + first, keep_counts.data());
  }
  native->PSSetShaderResources(OCCLUSION_SLOT, static_cast<UINT>(drawn.shadow_views.size()), drawn.shadow_views[0].GetAddressOf());
  drawn = {};
  for (auto* target : targets) {
    if (target != nullptr) target->Release();
  }
  for (auto* view : output_views) {
    if (view != nullptr) view->Release();
  }
}

// The frame's late light: the request, then the mix into the light buffer, once, before its first reader.
inline void Resolve(ID3D11DeviceContext* native, Trigger trigger) {
  waiting.store(false, std::memory_order_relaxed);
  const Pending late = std::exchange(pending, {});
  const Frame frame = host.frame();
  if (late.frame != frame.number) return;
  resolved_frame = late.frame;
  report.trigger = trigger;
  const Textures& textures = frame.textures;
  const particle_history::DrawState kept(native);
  // The late surfaces' targets are read from here on.
  native->OMSetRenderTargets(0, nullptr, nullptr);
  host.before_shared_writes(native);
  // An old answer never shows: the helper writes alpha 1 where it traced.
  constexpr std::array<float, 4> NOT_TRACED = {};
  native->ClearUnorderedAccessViewFloat(textures.tint_target, NOT_TRACED.data());
  report.answered = host.trace(native);
  if (objects.depth_copy) native->CopyResource(objects.depth_copy.Get(), late.depth.Get());
  native->CopyResource(objects.light_copy.texture.Get(), late.light.Get());

  const std::array<ID3D11ShaderResourceView*, 9> views = {
      objects.light_copy.srv.Get(), frame.occlusion, frame.tint, textures.surface, textures.depth,
      objects.depth_view.Get(), objects.dark.srv.Get(), textures.visibility, textures.tint};
  static_assert(COMBINE_VIEWS_SLOT + std::tuple_size_v<decltype(views)> == particle_history::KEPT_VIEWS, "the views DrawState puts back");
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(frame.render_size[0]), .Height = static_cast<float>(frame.render_size[1]), .MaxDepth = 1.f};
  native->RSSetViewports(1, &viewport);
  native->RSSetState(objects.rasterizer.Get());
  native->IASetInputLayout(nullptr);
  native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  native->VSSetShader(objects.full_screen.Get(), nullptr, 0);
  native->HSSetShader(nullptr, nullptr, 0);
  native->DSSetShader(nullptr, nullptr, 0);
  native->GSSetShader(nullptr, nullptr, 0);
  native->PSSetShader(objects.combine.Get(), nullptr, 0);
  native->PSSetShaderResources(COMBINE_VIEWS_SLOT, static_cast<UINT>(views.size()), views.data());
  native->PSSetConstantBuffers(CONSTANTS_SLOT, 1, objects.constants.GetAddressOf());
  native->OMSetDepthStencilState(objects.no_depth.Get(), 0);
  native->OMSetBlendState(nullptr, nullptr, UINT_MAX);
  native->OMSetRenderTargets(1, late.light_target.GetAddressOf(), nullptr);
  native->Draw(3, 0);
  if (frame_trace::Tracing()) {
    constexpr std::array<std::string_view, 4> TRIGGER_NAMES = {"nothing", "a copy", "a bind", "its reader"};
    frame_trace::Mark(std::format("late light: {} draws mixed at {}{}, {} left for their other blending, the helper {}", report.draws,
                                  TRIGGER_NAMES.at(static_cast<size_t>(trigger)), (report.blended ? " (the game blends)" : ""), report.other_blend,
                                  (report.answered ? "answered" : "did not answer")));
  }
}

}  // namespace internal

// The late draws' callback: registered after everything else that binds for them (their caustics, clarity and bed stand then).
constexpr auto OnLateDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    // The runtime's own context: the module's draws raise no event of ReShade's.
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
    const uint32_t vertex_shader = renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::vertex_shader);
    if (!internal::BeforeDraw(native, command.matched_shader_hash, vertex_shader)) return {};
    return {.post_callback = [](Context& post, const void*) { internal::AfterDraw(post.arguments); }};
  }
};

// Whether late light waits for its mix: asked first at each trigger, all a frame without late draws pays.
inline bool Waiting() { return internal::waiting.load(std::memory_order_relaxed); }

// The triggers, each at its place in the add-on.
// The game copies `source` (the depth, or the light buffer: a copy reads it without a bind).
inline void OnCopy(ID3D11DeviceContext* native, ID3D11Resource* source) {
  if (!Waiting()) return;
  if (source == internal::pending.depth.Get() || source == internal::pending.light.Get()) {
    internal::Resolve(native, Trigger::COPY);
  }
}

// The game bound render targets: any but the late draws' own light buffer and depth end them.
inline void OnBind(ID3D11DeviceContext* native) {
  if (!Waiting()) return;
  std::array<ComPtr<ID3D11RenderTargetView>, internal::LIGHT_TARGET + 1> targets;
  ComPtr<ID3D11DepthStencilView> depth_target;
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets[0].GetAddressOf(), depth_target.GetAddressOf());
  ComPtr<ID3D11Resource> light;
  ComPtr<ID3D11Resource> depth;
  if (const auto& light_target = targets[internal::LIGHT_TARGET]; light_target) light_target->GetResource(light.GetAddressOf());
  if (depth_target) depth_target->GetResource(depth.GetAddressOf());
  if (light != internal::pending.light || depth != internal::pending.depth) {
    internal::Resolve(native, Trigger::BIND);
  }
}

// The game's first pass that reads the light buffer (its reflection pass), before it reads.
inline void OnReader(ID3D11DeviceContext* native) {
  if (Waiting()) {
    internal::Resolve(native, Trigger::READER);
  }
}

// At each present: late light still waiting was never mixed, which no known frame does.
inline void OnPresent() {
  if (internal::objects.device) {
    // Another size of the bridge's textures, its late ones gone (the bridge itself stays at its size for DLSS) or Shadows Only off:
    // nothing of ours, the game's depth buffer among it, waits for a water that may never come.
    const Frame frame = internal::host.frame();
    if (!frame.shadows_only || frame.textures.depth_target == nullptr || frame.textures.width != internal::objects.width
        || frame.textures.height != internal::objects.height) {
      internal::objects = {};
    }
  }
  if (!internal::waiting.exchange(false, std::memory_order_relaxed)) return;
  internal::pending = {};
  if (!std::exchange(internal::unresolved_logged, true)) {
    renodx::utils::log::e("[Total War] Late light: a frame ended before its water's light was mixed (", internal::report.draws, " draws).");
  }
}

// The draws, trigger and answer of the last frame with a late draw (its `frame`), for the test.
inline const Report& LastReport() { return internal::report; }

inline void Release() {
  internal::waiting.store(false, std::memory_order_relaxed);
  internal::pending = {};
  internal::drawn = {};
  internal::objects = {};
}

// The game's device is going away: the module's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (internal::objects.device.Get() == native) Release();
}

// After every other callback of the late draws (rt_scene::InstallShadowReaders, water_effects::OnWaterDraw, OnWaterBed). Test
// only: RENODX_TW_LATE_LIGHT=0, the shadow of the ground under the water as before.
inline void Install(const Host& host) {
  internal::host = host;
  std::array<char, 2> value = {};
  internal::enabled = !(GetEnvironmentVariableA("RENODX_TW_LATE_LIGHT", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '0');
  for (const uint32_t shader_hash : internal::PIXEL_SHADERS) {
    renodx::utils::command_action::Register(OnLateDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(OnLateDraw);
  Release();
}

}  // namespace twattila::late_light
