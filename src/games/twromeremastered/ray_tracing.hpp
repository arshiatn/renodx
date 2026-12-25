/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <mutex>
#include <shared_mutex>

#include <embed/shaders.h>
#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../talesofarise_dlss/native_state.hpp"
#include "../twattila/rt_core.hpp"
#include "../twattila/rt_scene.hpp"
#include "./dlaa.hpp"
#include "./trace_reads.hpp"

// Ray tracing (the graphics page, off; tools\tw\romeremastered\plan_1114.md items 6 / 6b): Rome Remastered's scene
// through the Total War helper (twattila/rt_core.hpp; renodx-tw-dlaa64.exe next to the addon, its own D3D12 device with
// DXR). ATN's 2026-11-14 traces (level A): a depth prepass into the scene's D32 depth (no target, depth written) draws the
// terrain, buildings, trees and units with the main camera (VS b5), the cascades go into their own D16 atlas. The scene:
// those prepass draws (the units, the grass, the far trees' camera-facing cards and the terrain's coplanar overlays left
// out: the game's cascades keep shadowing them) streamed out through the game's own vertex shaders every frame (Feral's
// object matrix at VS b7 is one buffer written again for each draw: a kept capture's key would stand for every object of
// its mesh). At ASSAO's apply (AO_APPLY_PIXEL_SHADERS, before the cascades; the shadow mask's resolve if it has none) the sun from
// the frame constants (PS b8 c2: rt_frame_sun) and the trace from the scene's depth and the main camera (dlaa.hpp keeps
// both); after the apply the traced ambient visibility takes the place of ASSAO's (Multiply), after the resolve
// (CSMResolvePS) the traced sun visibility multiplies the mask's red (rt_multiply): the cascades stay, they alone cast what
// is left out of the scene. The
// resolve's compute form (CSMResolveCS: only a tick box in Feral's developer menu turns it on) is left as it is. Its scene shaders' code is kept from the
// game's start: Install only when a row is on at launch.
namespace twromeremastered::ray_tracing {

using Microsoft::WRL::ComPtr;

// The rows (rt_scene::AppendSettings', on the graphics page; restart after turning sun shadows or AO on).
static twattila::rt_scene::Sliders sliders;
// Ray Tracing Battle Objects (Test): the untested draws let in (SceneDraw): 0 none, 1 solid ones, 2 all (v11).
static float battle_scene = 0.f;
// The helper's ray tracing device started again (a GPU reset or a stall) while Solid or All was traced: the untested
// draws stay out until the game starts again (ATN's 2026-11-14 battle reset twice in 8 s, the second 0.2 s after the
// scene came back; the reset hunt reproduced neither offline).
static bool battle_scene_held = false;
// ASSAO's last pass (PSApply's target): the game picks it by its SSAO quality, from the second step on, at the lowest, below.
constexpr std::array<uint32_t, 3> AO_APPLY_PIXEL_SHADERS = {0x6A73BA10, 0x8C4C139B, 0x9408D362};

namespace internal {

// Left out of the scene: the terrain's overlays (decals on it, coplanar), the far trees' cards (VegetationBillboard), the
// grass (dx11_*.hlsl names in the dump), the units' banners (UnitBanner: their own matrix at b0, not the main camera the
// captures' clip positions go back to the world with).
constexpr std::array<uint32_t, 21> LEFT_OUT_VERTEX_SHADERS = {
    0x125EEF55, 0x7B3C7C53,                                                                          // Terrain VSMain_Overlay
    0x06B8B162, 0x877C08D1,                                                                          // VegetationBillboard
    0x042BA9A4, 0x04E771DF, 0x1839A2B1, 0x4924C5B3, 0x52F0A4C0, 0x5BEFF427, 0x5ED0AC07, 0x5FCD386C,  // Grass
    0x66EEA96B, 0x671B29EC, 0x826801BF, 0x94FB8B52, 0xA89883E8, 0xCC8EBFC5, 0xDAE92850, 0xEB0971B3,
    0xB6E1E42E,                                                                                      // UnitBanner
};

// Traced without a GPU reset (ATN's 2026-11-14 run at 67%: 1.5 min of the campaign map, its terrain, trees and
// buildings). The same run's battle reset the helper's device twice within seconds of its start (its own terrain, trees,
// props and alpha-tested plants in the scene, none of them in the campaign's); the others stay out unless
// battle_scene lets them in.
// The battle's terrain in the prepass (Terrain.hlsl VSMain, depth only; ATN's battle traces).
constexpr uint32_t BATTLE_TERRAIN_VERTEX_SHADER = 0x7DD754DA;

constexpr std::array<uint32_t, 4> TESTED_VERTEX_SHADERS = {
    0x8A00B527,  // AerialMap
    0xCDDA64F8,  // AerialMapTrees
    0x9594545F,  // PBR
    0x77472F17,  // BasicLit
};

// The helper's ray tracing device count as last seen, and the last trace's tick (the helper releases an unused scene only
// after 10 s without one: a new count within 5 s of a trace is a lost or stalled device).
static uint32_t helper_device = 0;
static uint64_t trace_tick = 0;

struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11ComputeShader> sun;
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> multiply;
  ComPtr<ID3D11PixelShader> multiply_half;  // into a target of half the render's size
  ComPtr<ID3D11BlendState> multiply_red;   // the target's red x the source
  ComPtr<ID3D11BlendState> unshadow_red;   // the target's red x (1 - the source): an occlusion (contact_shadows.hpp)
  ComPtr<ID3D11RasterizerState> no_cull;
  // rt_positions_double and its constants (none on a GPU without doubles: rt_core's float positions).
  ComPtr<ID3D11ComputeShader> positions;
  ComPtr<ID3D11Buffer> positions_constants;
  bool failed = false;
};

struct State {
  std::shared_mutex mutex;
  Objects objects;  // on the game's device
};
static State state;
static bool installed = false;

// rt_positions_double's constants.
struct PositionConstants {
  std::array<double, 16> inverse;  // the jittered view-projection's (rows act on row vectors)
  std::array<float, 4> camera;
  std::array<uint32_t, 4> size;
};

// A prepass draw into the scene's depth (no target, depth written), its vertex shader not left out: its pixel shader's
// coverage (rt_core's SceneCoverage), captured every frame; an untested one's only as battle_scene lets it in.
inline bool SceneDraw(ID3D11DeviceContext* native, twattila::rt_scene::SceneShader* shader) {
  if (std::ranges::find(trace_reads::UNIT_VERTEX_SHADERS, shader->hash) != trace_reads::UNIT_VERTEX_SHADERS.end()
      || std::ranges::find(LEFT_OUT_VERTEX_SHADERS, shader->hash) != LEFT_OUT_VERTEX_SHADERS.end()) {
    return false;
  }
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11DepthStencilView> depth_view;
  native->OMGetRenderTargets(1, target.GetAddressOf(), depth_view.GetAddressOf());
  if (target || !depth_view) return false;
  const ComPtr<ID3D11ShaderResourceView> scene_depth = dlaa::SceneDepth();
  if (!scene_depth) return false;
  ComPtr<ID3D11Resource> depth_resource;
  depth_view->GetResource(depth_resource.GetAddressOf());
  ComPtr<ID3D11Resource> scene_resource;
  scene_depth->GetResource(scene_resource.GetAddressOf());
  if (depth_resource != scene_resource) return false;
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil_reference = 0;
  native->OMGetDepthStencilState(depth_state.GetAddressOf(), &stencil_reference);
  D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL};
  if (depth_state) depth_state->GetDesc(&depth_desc);
  if (!depth_desc.DepthEnable || depth_desc.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ALL) return false;
  if (!twattila::rt_scene::SceneCoverage(native, shader)) return false;
  if (std::ranges::find(TESTED_VERTEX_SHADERS, shader->hash) == TESTED_VERTEX_SHADERS.end()
      && (battle_scene_held || battle_scene < (shader->foliage ? 2.f : 1.f))) {
    return false;
  }
  shader->dynamic = true;
  // Each draw its own capture: one mesh drawn with other object matrices (VS b7, outside rt_core's key) is other triangles.
  shader->every_draw = true;
  // The battle's terrain: its triangles longer than a part's 200 m stay in (the helper's MAX_EDGE, as for terrain).
  shader->terrain = shader->hash == BATTLE_TERRAIN_VERTEX_SHADER;
  return true;
}

inline void OnPresent(reshade::api::command_queue*, reshade::api::swapchain*, const reshade::api::rect*, const reshade::api::rect*,
                      uint32_t, const reshade::api::rect*) {
  // The rows as Attila's (they need an upscaler: DLSS), the render's scale the game's.
  twattila::rt_scene::Settings settings = twattila::rt_scene::SettingsOf(sliders, dlaa::sliders, 0.f, dlaa::RenderScale());
  dlaa::rays = settings.sun_shadows || settings.ambient_occlusion;
  // Solid and All are tests: the helper's device with DRED and the log's details (where the GPU stopped, the left-out
  // triangles by vertex shader), as Log Details gives them; the device reads it at its start.
  settings.debug_log |= battle_scene > 0.f;
  if (const uint32_t device = twattila::dlaa_bridge::RayTracingDevice(); device != helper_device) {
    helper_device = device;
    if (battle_scene > 0.f && !battle_scene_held && GetTickCount64() < trace_tick + 5000) {
      battle_scene_held = true;
      renodx::utils::log::w(
          "[Total War] Ray tracing: the helper's device started again with Battle Objects at Solid or All: the rays see the"
          " tested objects only until the game starts again (why: renodx-tw-dlaa64.log).");
    }
  }
  twattila::rt_scene::Update(settings);
}

// The game's `device` is going away: the objects on it with it (OnDestroyDevice, contact_shadows.hpp).
inline void ReleaseObjects(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(state.mutex);
  if (state.objects.device.Get() == native) state.objects = {};
}

inline void OnDestroyDevice(reshade::api::device* device) {
  twattila::rt_scene::OnDestroyDevice(device);
  ReleaseObjects(device);
}

// The objects on the game's `device` (made again when it changes; Trace, contact_shadows.hpp); false: not available.
inline bool MakeObjects(ID3D11Device* device) {
  {
    const std::shared_lock lock(state.mutex);
    if (state.objects.device.Get() == device) return !state.objects.failed;
  }
  const std::unique_lock lock(state.mutex);
  auto& objects = state.objects;
  if (objects.device.Get() == device) return !objects.failed;
  objects = {.device = device};
  D3D11_BLEND_DESC blend_desc = {};
  blend_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ZERO, .DestBlend = D3D11_BLEND_SRC_COLOR,
                                .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ZERO, .DestBlendAlpha = D3D11_BLEND_ONE,
                                .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED};
  D3D11_BLEND_DESC unshadow_desc = blend_desc;
  unshadow_desc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_COLOR;
  const D3D11_RASTERIZER_DESC raster_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  objects.failed = !talesofarise::dlss::MakeContextState(device, &objects.private_state)
                   || FAILED(device->CreateComputeShader(__rt_frame_sun.data(), __rt_frame_sun.size(), nullptr, objects.sun.GetAddressOf()))
                   || FAILED(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr, objects.full_screen.GetAddressOf()))
                   || FAILED(device->CreatePixelShader(__rt_multiply.data(), __rt_multiply.size(), nullptr, objects.multiply.GetAddressOf()))
                   || FAILED(device->CreatePixelShader(__rt_multiply_half.data(), __rt_multiply_half.size(), nullptr, objects.multiply_half.GetAddressOf()))
                   || FAILED(device->CreateBlendState(&blend_desc, objects.multiply_red.GetAddressOf()))
                   || FAILED(device->CreateBlendState(&unshadow_desc, objects.unshadow_red.GetAddressOf()))
                   || FAILED(device->CreateRasterizerState(&raster_desc, objects.no_cull.GetAddressOf()));
  const D3D11_BUFFER_DESC positions_desc = {.ByteWidth = sizeof(PositionConstants), .Usage = D3D11_USAGE_DEFAULT,
                                            .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  if (!objects.failed
      && (FAILED(device->CreateComputeShader(__rt_positions_double.data(), __rt_positions_double.size(), nullptr, objects.positions.GetAddressOf()))
          || FAILED(device->CreateBuffer(&positions_desc, nullptr, objects.positions_constants.GetAddressOf())))) {
    objects.positions.Reset();
  }
  if (objects.failed) {
    renodx::utils::log::w("[Rome Remastered] Ray tracing and Bend Screen-Space Shadows: off, their shaders or states couldn't be made.");
  }
  return !objects.failed;
}

// The camera's rows for rt_core's Host::clip_relative (rows act on column vectors there): row `axis` the inverse's column
// less its w column x the eye, in doubles (a clip position's offset from the eye, no division), row 3 the eye.
inline std::array<float, 16> RelativeInverse(const dlaa::internal::Camera& camera) {
  std::array<float, 16> relative = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    for (size_t row = 0; row < 4; ++row) {
      relative[(axis * 4) + row] =
          static_cast<float>(camera.inverse_rows[(row * 4) + axis] - (camera.inverse_rows[(row * 4) + 3] * static_cast<double>(camera.position[axis])));
    }
    relative[12 + axis] = camera.position[axis];
  }
  relative[15] = 1.f;
  return relative;
}

// The scene's `depth` (`size`) into `positions` and the camera into `sun`'s texel 1 as rt_core's rt_positions writes them,
// unprojected in doubles (rt_positions_double); false: no doubles on this GPU (Trace leaves them to rt_positions).
inline bool WritePositions(ID3D11DeviceContext1* native, ID3D11ShaderResourceView* depth, const dlaa::internal::Camera& camera,
                           ID3D11UnorderedAccessView* positions, ID3D11UnorderedAccessView* sun, const std::array<UINT, 2>& size) {
  const std::shared_lock lock(state.mutex);
  const auto& objects = state.objects;
  if (objects.failed || !objects.positions) return false;
  const PositionConstants constants = {
      .inverse = camera.inverse_rows,
      .camera = {camera.position[0], camera.position[1], camera.position[2], 1.f},
      .size = {size[0], size[1], 0, 0},
  };
  native->UpdateSubresource(objects.positions_constants.Get(), 0, nullptr, &constants, 0, 0);
  const talesofarise::dlss::ContextStateScope scope(native, objects.private_state.Get());
  const std::array<ID3D11UnorderedAccessView*, 2> outputs = {positions, sun};
  native->CSSetShader(objects.positions.Get(), nullptr, 0);
  native->CSSetConstantBuffers(0, 1, objects.positions_constants.GetAddressOf());
  native->CSSetShaderResources(0, 1, &depth);
  native->CSSetUnorderedAccessViews(0, 2, outputs.data(), nullptr);
  native->Dispatch((size[0] + 7) / 8, (size[1] + 7) / 8, 1);
  return true;
}

// Multiply's last answer for ASSAO's target: the rays' AO stands in the game's place (AmbientReplaced).
static std::atomic_bool ambient_replaced = false;

// The multiply draw (Multiply, contact_shadows.hpp; test/tw_romer_rays): `target`'s red times `visibility` (`occlusion`:
// times 1 - it), in the addon's own context state (the game's put back after). `half`: the target is half the render's size
// (dlaa::HalfSize).
inline void DrawMultiply(ID3D11DeviceContext1* native, ID3D11RenderTargetView* target, ID3D11ShaderResourceView* visibility, bool occlusion, bool half) {
  ComPtr<ID3D11Resource> target_resource;
  target->GetResource(target_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> target_texture;
  if (FAILED(target_resource.As(&target_texture))) return;
  D3D11_TEXTURE2D_DESC target_desc = {};
  target_texture->GetDesc(&target_desc);
  const std::shared_lock lock(state.mutex);
  const auto& objects = state.objects;
  if (objects.failed || !objects.multiply) return;
  const talesofarise::dlss::ContextStateScope scope(native, objects.private_state.Get());
  const auto& blend = (occlusion ? objects.unshadow_red : objects.multiply_red);
  const auto& multiply = (half ? objects.multiply_half : objects.multiply);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(target_desc.Width), .Height = static_cast<float>(target_desc.Height), .MaxDepth = 1.f};
  native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  native->VSSetShader(objects.full_screen.Get(), nullptr, 0);
  native->PSSetShader(multiply.Get(), nullptr, 0);
  native->PSSetShaderResources(0, 1, &visibility);
  native->RSSetState(objects.no_cull.Get());
  native->RSSetViewports(1, &viewport);
  native->OMSetBlendState(blend.Get(), nullptr, 0xFFFFFFFF);
  native->OMSetRenderTargets(1, &target, nullptr);
  native->Draw(3, 0);
}

inline ID3D11DeviceContext* ImmediateContext(reshade::api::command_list* cmd_list) {
  if (!dlaa::rays || cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return nullptr;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  return (native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE ? native : nullptr);
}

}  // namespace internal

inline const twattila::rt_scene::Host HOST = {
    // The scene's depth at the render size (below 100% smaller than the bridge, DLSS's output).
    .render_size = dlaa::SceneSize,
    .guides_written = [] { return false; },
    // The captures' clip positions go back to the world with the trace's camera (the prepass's: one camera a frame).
    .capture_camera = [](ID3D11DeviceContext*, twattila::rt_scene::Camera*) { return true; },
    .scene_draw = internal::SceneDraw,
    .mask_uv_scales = true,
    .depth_at_render_size = true,
    // The captures' clip positions as offsets from the eye (rt_vertices with RT_VERTICES_RELATIVE: RelativeInverse).
    .clip_relative = true,
    // The anti-aliasing sees a camera cut after the trace.
    .cut_at_trace = true,
};

// Before ASSAO's apply or the shadow mask's resolve (PS b8 bound: the frame constants): the sun from them, then this
// frame's trace (once a frame).
inline void Trace(reshade::api::command_list* cmd_list) {
  ID3D11DeviceContext* native = internal::ImmediateContext(cmd_list);
  if (native == nullptr) return;
  // Traced already this frame (at ASSAO's apply; the shadow mask's resolve asks too).
  if (const auto [sun, ambient] = twattila::rt_scene::Visibilities(); sun != nullptr || ambient != nullptr) return;
  dlaa::internal::Camera camera;
  const ComPtr<ID3D11ShaderResourceView> depth = dlaa::SceneDepth();
  ComPtr<ID3D11Buffer> frame_constants;
  native->PSGetConstantBuffers(8, 1, frame_constants.GetAddressOf());
  ComPtr<ID3D11DeviceContext1> native1;
  if (!depth || !frame_constants || !dlaa::MainCamera(&camera) || FAILED(native->QueryInterface(IID_PPV_ARGS(native1.GetAddressOf())))) {
    return;
  }
  ComPtr<ID3D11Resource> depth_resource;
  depth->GetResource(depth_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> depth_texture;
  if (FAILED(depth_resource.As(&depth_texture))) return;
  D3D11_TEXTURE2D_DESC depth_desc = {};
  depth_texture->GetDesc(&depth_desc);
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (!internal::MakeObjects(device.Get())) return;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11ComputeShader> sun_shader;
  {
    const std::shared_lock lock(internal::state.mutex);
    private_state = internal::state.objects.private_state;
    sun_shader = internal::state.objects.sun;
  }
  if (!private_state || !sun_shader) return;
  auto& bridge = twattila::dlaa_bridge::bridge;
  if (!dlaa::PrepareBridge(device.Get(), depth_desc.Width, depth_desc.Height) || !bridge.rt_sun.uav || !bridge.rt_positions.uav) return;
  {
    const talesofarise::dlss::ContextStateScope scope(native1.Get(), private_state.Get());
    native->CSSetShader(sun_shader.Get(), nullptr, 0);
    native->CSSetConstantBuffers(0, 1, frame_constants.GetAddressOf());
    native->CSSetUnorderedAccessViews(0, 1, bridge.rt_sun.uav.GetAddressOf(), nullptr);
    native->Dispatch(1, 1, 1);
  }
  internal::trace_tick = GetTickCount64();
  // The pixels' positions in doubles here (rt_core's in floats from the depth without doubles on this GPU); the captures'
  // through the relative inverse (Host::clip_relative).
  const bool positions_written = internal::WritePositions(native1.Get(), depth.Get(), camera, bridge.rt_positions.uav.Get(), bridge.rt_sun.uav.Get(),
                                                          {depth_desc.Width, depth_desc.Height});
  twattila::rt_scene::Trace(native, (positions_written ? nullptr : depth.Get()),
                            {
                                .view_projection = dlaa::internal::Transposed(camera.jittered_view_projection),
                                .inverse_view_projection = dlaa::internal::Transposed(camera.inverse_view_projection),
                                .position = camera.position,
                                .relative_inverse = internal::RelativeInverse(camera),
                            });
}

// This frame's traced AO in place of the game's (ASSAO's output and the trees' AO drawn into it after: Multiply, TreeAOInject).
inline bool AmbientReplaced() {
  return sliders.ambient_occlusion != 0.f && twattila::rt_scene::Visibilities()[1] != nullptr
         && internal::ambient_replaced.load(std::memory_order_relaxed);
}

// After ASSAO's apply (`ambient`) or the shadow mask's resolve: this frame's traced visibility multiplies the target's red
// (true: it did). ASSAO's target is cleared to open first: the rays' AO in place of the game's, never on top of it (ATN
// 2026-11-16; its 372 readers in the dump read its red only). A target of neither the render's size nor half of it (the shadow
// mask's at Shadow Resolution Low and Medium) is left as the game drew it, said once.
inline bool Multiply(reshade::api::command_list* cmd_list, bool ambient) {
  if (ambient) {
    internal::ambient_replaced.store(false, std::memory_order_relaxed);
  }
  if ((ambient ? sliders.ambient_occlusion : sliders.sun_shadows) == 0.f) return false;
  ID3D11DeviceContext* native = internal::ImmediateContext(cmd_list);
  if (native == nullptr) return false;
  ID3D11ShaderResourceView* visibility = twattila::rt_scene::Visibilities()[ambient ? 1 : 0];
  ComPtr<ID3D11RenderTargetView> target;
  native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  ComPtr<ID3D11DeviceContext1> native1;
  if (visibility == nullptr || !target || FAILED(native->QueryInterface(IID_PPV_ARGS(native1.GetAddressOf())))) return false;
  ComPtr<ID3D11Resource> target_resource;
  target->GetResource(target_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> target_texture;
  if (FAILED(target_resource.As(&target_texture))) return false;
  D3D11_TEXTURE2D_DESC target_desc = {};
  target_texture->GetDesc(&target_desc);
  const auto [width, height] = dlaa::SceneSize();
  const bool half = dlaa::HalfSize(target_desc, width, height);
  if (!half && (target_desc.Width != width || target_desc.Height != height)) {
    static std::atomic_bool said = false;
    if (!said.exchange(true, std::memory_order_relaxed)) {
      renodx::utils::log::w(std::format("[Rome Remastered] Ray tracing: the game's {} is {}x{}, the render {}x{}: the game's stays.",
                                        (ambient ? "ambient occlusion" : "shadow mask"), target_desc.Width, target_desc.Height, width, height));
    }
    return false;
  }
  if (ambient) {
    internal::ambient_replaced.store(true, std::memory_order_relaxed);
    constexpr std::array<float, 4> OPEN = {1.f, 1.f, 1.f, 1.f};
    native->ClearRenderTargetView(target.Get(), OPEN.data());
  }
  internal::DrawMultiply(native1.Get(), target.Get(), visibility, false, half);
  return true;
}

// At the addon's start, with a row on (the scene's shaders kept from the game's start).
inline void Install() {
  internal::installed = true;
  twattila::rt_scene::InstallScene({}, HOST);
  reshade::register_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::register_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
}

inline void Uninstall() {
  if (!internal::installed) return;
  internal::installed = false;
  dlaa::rays = false;
  twattila::rt_scene::UninstallScene();
  reshade::unregister_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::unregister_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
}

}  // namespace twromeremastered::ray_tracing
