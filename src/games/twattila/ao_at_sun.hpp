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
#include <climits>
#include <cstdint>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <type_traits>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./anti_aliasing.hpp"
#include "./ao_pass.hpp"
#include "./frame_history.hpp"
#include "./light_bounce.hpp"
#include "./pass_timing.hpp"
#include "./rt_scene.hpp"

// GT-VBAO in the frames without the game's AO pass: its SSAO off, as every graphics preset of Attila, Rome II and Thrones of
// Britannia but the top one leaves it. Ours was drawn in place of that pass alone, so the row did nothing there. It needs
// the depth and the camera, not the game's AO [NV: RTXPT GTAOPass.hlsl:38-43 (the depth hierarchy and the normals),
// IntroSample.cpp:172-191 (after the G-buffer, before the lights)]: at the frame's first sun draw of the main view, whose
// G-buffer is whole then, ours is drawn from that draw's depth and camera, and every sun draw reads it at its ao_slot (where
// the game binds a white texture with its SSAO off, or whatever is there), as the listed readers do (ao_readers.hpp).
// Where the game's pass ran this frame nothing happens here (ours is in its target already, or the game's
// AO is), so two AOs never meet. With the game's MSAA (a multisampled depth) nothing either.
// With the Light Bounce drawn too, one march gives both (light_bounce.hpp SharesMask): it runs here whether or not the game's pass did,
// which is left white then (ao_pass.hpp OnSharedAmbientDraw).
// Torch and fire light takes none of it, nor of the rays' AO: direct light has no ambient occlusion [NV: RTXPT
// DeferredLightingCombine.hlsl:135-137, RTXDI CompositingPass.hlsl:100]. Its shaders multiply their light by the AO they read at the
// sun draws' slot, so the game's white is back there after each sun draw.
// Each pass draws with its own objects (ao_pass.hpp, or the host's dispatch), so its history, filter, resolution and depth
// levels are what they are in the game's pass; a change of the player's SSAO setting in a battle changes the place only.
// D3D11. Test: test/tw_ao_at_sun.
namespace twattila::ao_at_sun {

using Microsoft::WRL::ComPtr;

// A game's part (Install), its data kept for as long as it is installed. One of `pass` and `dispatch`.
struct Host {
  // The game's AO passes ours stands in for (pixel or compute shaders): one that ran keeps this from drawing.
  std::span<const uint32_t> game_passes;
  // The pixel pass (ao_pass.hpp): builds that take everything from the depth (t0, a point sampler at s0) and the camera (b0).
  const ao_pass::AmbientOcclusionDraw* pass = nullptr;
  // The compute pass: writes u0 from the depth at t`depth_slot` and the camera at b`camera_slot`, all bound then (the host's
  // line_sweep_ao::DispatchInstead with the builds of its game pass's place). False: not drawn.
  bool (*dispatch)(reshade::api::command_list* cmd_list) = nullptr;
  UINT depth_slot = 0;
  UINT camera_slot = 0;
  DXGI_FORMAT format = DXGI_FORMAT_R16_FLOAT;  // the game's AO target's
};

namespace internal {

// Made on the game's device, again when it changes (the texture again when its size does).
struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;     // Host::pass
  ComPtr<ID3D11UnorderedAccessView> output;  // Host::dispatch
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11DepthStencilState> no_depth;
  ComPtr<ID3D11SamplerState> point_clamp;
  std::array<UINT, 2> size = {};
  bool failure_logged = false;
};

struct Runtime {
  std::shared_mutex mutex;
  Host host;
  bool wanted = false;  // GT-VBAO this frame (Update)
  // This frame's, from its first event on (Update clears them).
  bool game_pass_ran = false;
  bool tried = false;
  bool drawn = false;
  ComPtr<ID3D11ShaderResourceView> game_view;  // at the first sun draw's ao_slot before ours (compared only)
  DeviceObjects objects;
};

static Runtime runtime;

// Whether the game's pass has this frame's AO, so that nothing is drawn or bound here (SharesMask: its picture is white).
inline bool GamePassHasIt() { return runtime.game_pass_ran && !light_bounce::SharesMask(); }

// The game's own AO pass, whatever the view: its SSAO is one setting for every view. (No test of the viewport: a chain that
// starts with a downsample, Troy's and Pharaoh's SSAO 2, may draw a target smaller than the view.)
constexpr auto OnGamePass = []<typename Context>(Context& /*command*/) -> renodx::utils::command_action::CallbackResult<Context> {
  const std::unique_lock lock(runtime.mutex);
  runtime.game_pass_ran = true;
  return {};
};

// Each sun draw's first hook, so its finalize is the last: the game's view at the ao_slot again after what was bound for the draw, ours
// or the rays' (rt_scene OnSunDraw, also where the game's pass ran: it can leave the trace to these draws).
constexpr auto OnSunDrawSlot = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = ao_pass::internal::NativeContext(command.cmd_list);
  if (native == nullptr) return {};
  {
    const std::shared_lock lock(runtime.mutex);
    if (!rt_scene::internal::active.load(std::memory_order_relaxed) && (GamePassHasIt() || !runtime.wanted)) return {};
  }
  ID3D11ShaderResourceView* game_view = nullptr;  // its reference held until then
  native->PSGetShaderResources(command.template GetCallbackData<T>().ao_slot, 1, &game_view);
  return {.post_data = game_view, .finalize_callback = [](Context& drawn, const void* data) {
            auto* view = static_cast<ID3D11ShaderResourceView*>(const_cast<void*>(data));
            if (auto* drawn_native = ao_pass::internal::NativeContext(drawn.cmd_list); drawn_native != nullptr) {
              drawn_native->PSSetShaderResources(drawn.template GetCallbackData<T>().ao_slot, 1, &view);
            }
            if (view != nullptr) {
              view->Release();
            }
          }};
};

constexpr auto OnSunDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = ao_pass::internal::NativeContext(command.cmd_list);
  if (native == nullptr) return {};
  const std::unique_lock lock(runtime.mutex);
  if (!runtime.wanted || GamePassHasIt() || !frame_history::MainViewport(native)) return {};
  const auto& draw = command.template GetCallbackData<T>();
  ComPtr<ID3D11ShaderResourceView> depth;
  native->PSGetShaderResources(draw.gbuffer_slot + 3, 1, depth.GetAddressOf());
  if (!depth) return {};
  ComPtr<ID3D11Resource> depth_resource;
  depth->GetResource(depth_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> depth_texture;
  if (FAILED(depth_resource.As(&depth_texture))) return {};
  D3D11_TEXTURE2D_DESC depth_desc = {};
  depth_texture->GetDesc(&depth_desc);
  if (depth_desc.SampleDesc.Count != 1) return {};
  // The main view's G-buffer is as large as the display: a small view with textures of its own (a portrait) fills them as the
  // main one does, and with Anti-Aliasing off MainViewport takes every view before the tone mapper.
  if (anti_aliasing::DisplaySize() != std::array<uint32_t, 2>{depth_desc.Width, depth_desc.Height}) return {};
  // The main view fills its part from the textures' corner (MainViewport takes every viewport at 100%: another view's is smaller).
  std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_viewports = {};
  UINT game_viewport_count = static_cast<UINT>(game_viewports.size());
  native->RSGetViewports(&game_viewport_count, game_viewports.data());
  const std::array<UINT, 2> view_size = frame_history::RenderSize(depth_desc.Width, depth_desc.Height);
  if (game_viewport_count == 0 || game_viewports[0].TopLeftX != 0.f || game_viewports[0].TopLeftY != 0.f
      || game_viewports[0].Width != static_cast<float>(view_size[0]) || game_viewports[0].Height != static_cast<float>(view_size[1])) {
    return {};
  }

  if (!runtime.tried) {
    runtime.tried = true;
    const Host& host = runtime.host;
    auto& objects = runtime.objects;
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    if (objects.device != device) {
      objects = {};
      objects.device = device;
    }
    // The size the sun draws read their AO at: the view over the whole texture (Attila's: rt_scene Host::sun_ao_whole_view), else
    // as their G-buffer, the view in its corner.
    const bool whole_view = rt_scene::internal::host.sun_ao_whole_view;
    const std::array<UINT, 2> size = (whole_view ? view_size : std::array<UINT, 2>{depth_desc.Width, depth_desc.Height});
    HRESULT made = S_OK;
    const auto make = [&made](auto create) {
      if (SUCCEEDED(made)) {
        made = create();
      }
    };
    if (objects.size != size) {
      objects.texture.Reset();
      objects.target.Reset();
      objects.output.Reset();
      objects.view.Reset();
      const D3D11_TEXTURE2D_DESC desc = {
          .Width = size[0],
          .Height = size[1],
          .MipLevels = 1,
          .ArraySize = 1,
          .Format = host.format,
          .SampleDesc = {.Count = 1},
          .Usage = D3D11_USAGE_DEFAULT,
          .BindFlags = static_cast<UINT>(D3D11_BIND_SHADER_RESOURCE | (host.pass != nullptr ? D3D11_BIND_RENDER_TARGET : D3D11_BIND_UNORDERED_ACCESS)),
      };
      make([&] { return device->CreateTexture2D(&desc, nullptr, objects.texture.GetAddressOf()); });
      make([&] { return device->CreateShaderResourceView(objects.texture.Get(), nullptr, objects.view.GetAddressOf()); });
      if (host.pass != nullptr) {
        make([&] { return device->CreateRenderTargetView(objects.texture.Get(), nullptr, objects.target.GetAddressOf()); });
      } else {
        make([&] { return device->CreateUnorderedAccessView(objects.texture.Get(), nullptr, objects.output.GetAddressOf()); });
      }
      objects.size = (SUCCEEDED(made) ? size : std::array<UINT, 2>{});
    }
    if (host.pass != nullptr && !objects.point_clamp) {
      constexpr D3D11_RASTERIZER_DESC RASTERIZER = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
      constexpr D3D11_DEPTH_STENCIL_DESC NO_DEPTH = {.DepthEnable = FALSE, .DepthFunc = D3D11_COMPARISON_ALWAYS};
      // As the game's own at its AO pass's s0 (the recordings of 2026-12-04 and 12-13).
      constexpr D3D11_SAMPLER_DESC POINT_CLAMP = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                                  .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                                  .MaxLOD = D3D11_FLOAT32_MAX};
      make([&] { return device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr, objects.vertex_shader.ReleaseAndGetAddressOf()); });
      make([&] { return device->CreateRasterizerState(&RASTERIZER, objects.rasterizer.ReleaseAndGetAddressOf()); });
      make([&] { return device->CreateDepthStencilState(&NO_DEPTH, objects.no_depth.ReleaseAndGetAddressOf()); });
      make([&] { return device->CreateSamplerState(&POINT_CLAMP, objects.point_clamp.GetAddressOf()); });
    }
    if (FAILED(made)) {
      if (!objects.failure_logged) {
        renodx::utils::log::w(std::format("[Total War] Ambient Occlusion: could not make its texture at the sun draws ({} x {}, 0x{:08X}): none "
                                          "while the in-game SSAO is off.", size[0], size[1], static_cast<uint32_t>(made)));
        objects.failure_logged = true;
      }
      return {};
    }
    native->PSGetShaderResources(draw.ao_slot, 1, runtime.game_view.ReleaseAndGetAddressOf());
    ComPtr<ID3D11Buffer> camera;
    native->PSGetConstantBuffers(draw.camera_slot, 1, camera.GetAddressOf());

    const bool shared = light_bounce::SharesMask();
#if defined(RENODX_TW_TRACED_GI_FORM)
    if (shared) {
      // This frame's camera cut and jitter first, as BeginPass has them: the hooks that tell them come after this one at the draw.
      anti_aliasing::NoteMainCamera(camera.Get());
      runtime.drawn = light_bounce::TraceBefore(native, draw, objects.target.Get());
      if (runtime.drawn) {
        ao_pass::NoteOurs(objects.texture.Get(), objects.view.Get(), view_size);
      }
    } else
#endif
    if (host.pass != nullptr) {
      // The sun draw's bindings this changes, put back after it (BeginPass / EndPass keep the pass's own).
      std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
      std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_target_pointers = {};
      ComPtr<ID3D11DepthStencilView> game_depth_target;
      ComPtr<ID3D11BlendState> game_blend;
      std::array<FLOAT, 4> game_blend_factor = {};
      UINT game_sample_mask = 0;
      ComPtr<ID3D11DepthStencilState> game_depth_state;
      UINT game_stencil_reference = 0;
      ComPtr<ID3D11RasterizerState> game_rasterizer;
      ComPtr<ID3D11VertexShader> game_vertex_shader;
      ComPtr<ID3D11InputLayout> game_layout;
      D3D11_PRIMITIVE_TOPOLOGY game_topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
      ComPtr<ID3D11ShaderResourceView> game_first_view;
      ComPtr<ID3D11SamplerState> game_first_sampler;
      ComPtr<ID3D11Buffer> game_first_constants;
      native->OMGetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(), game_depth_target.GetAddressOf());
      for (size_t index = 0; index < game_targets.size(); ++index) game_targets[index].Attach(game_target_pointers[index]);
      native->OMGetBlendState(game_blend.GetAddressOf(), game_blend_factor.data(), &game_sample_mask);
      native->OMGetDepthStencilState(game_depth_state.GetAddressOf(), &game_stencil_reference);
      native->RSGetState(game_rasterizer.GetAddressOf());
      native->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
      native->IAGetInputLayout(game_layout.GetAddressOf());
      native->IAGetPrimitiveTopology(&game_topology);
      native->PSGetShaderResources(ao_pass::internal::DEPTH_SLOT, 1, game_first_view.GetAddressOf());
      native->PSGetSamplers(0, 1, game_first_sampler.GetAddressOf());
      native->PSGetConstantBuffers(ao_pass::internal::CAMERA_SLOT, 1, game_first_constants.GetAddressOf());

      // The sun draw's depth target is this depth: let go before the pass reads it.
      native->OMSetRenderTargets(1, objects.target.GetAddressOf(), nullptr);
      native->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
      native->OMSetDepthStencilState(objects.no_depth.Get(), 0);
      native->RSSetState(objects.rasterizer.Get());
      native->RSSetViewports(1, game_viewports.data());
      native->VSSetShader(objects.vertex_shader.Get(), nullptr, 0);
      native->IASetInputLayout(nullptr);
      native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      native->PSSetShaderResources(ao_pass::internal::DEPTH_SLOT, 1, depth.GetAddressOf());
      native->PSSetSamplers(0, 1, objects.point_clamp.GetAddressOf());
      native->PSSetConstantBuffers(ao_pass::internal::CAMERA_SLOT, 1, camera.GetAddressOf());
      constexpr renodx::utils::command_action::DrawArguments TRIANGLE = {.vertex_count = 3, .instance_count = 1};
      runtime.drawn = ao_pass::BeginPass(native, *host.pass, TRIANGLE);
      if (runtime.drawn) {
        {
          const pass_timing::OwnPass mark(native, "ao_at_sun", pass_timing::Stage::PIXEL);
          frame_history::DrawAgain(native, TRIANGLE);
        }
        ao_pass::EndPass(native);
      }

      native->PSSetShaderResources(ao_pass::internal::DEPTH_SLOT, 1, game_first_view.GetAddressOf());
      native->PSSetSamplers(0, 1, game_first_sampler.GetAddressOf());
      native->PSSetConstantBuffers(ao_pass::internal::CAMERA_SLOT, 1, game_first_constants.GetAddressOf());
      native->IASetPrimitiveTopology(game_topology);
      native->IASetInputLayout(game_layout.Get());
      native->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
      native->RSSetViewports(game_viewport_count, game_viewports.data());
      native->RSSetState(game_rasterizer.Get());
      native->OMSetDepthStencilState(game_depth_state.Get(), game_stencil_reference);
      native->OMSetBlendState(game_blend.Get(), game_blend_factor.data(), game_sample_mask);
      native->OMSetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(), game_depth_target.Get());
    } else {
      ComPtr<ID3D11ShaderResourceView> game_compute_depth;
      ComPtr<ID3D11Buffer> game_compute_camera;
      ComPtr<ID3D11UnorderedAccessView> game_compute_output;
      native->CSGetShaderResources(host.depth_slot, 1, game_compute_depth.GetAddressOf());
      native->CSGetConstantBuffers(host.camera_slot, 1, game_compute_camera.GetAddressOf());
      native->CSGetUnorderedAccessViews(0, 1, game_compute_output.GetAddressOf());
      constexpr UINT KEEP_COUNT = UINT_MAX;
      native->CSSetUnorderedAccessViews(0, 1, objects.output.GetAddressOf(), &KEEP_COUNT);
      native->CSSetShaderResources(host.depth_slot, 1, depth.GetAddressOf());
      native->CSSetConstantBuffers(host.camera_slot, 1, camera.GetAddressOf());
      {
        const pass_timing::OwnPass mark(native, "ao_at_sun", pass_timing::Stage::COMPUTE);
        runtime.drawn = host.dispatch(command.cmd_list);
      }
      native->CSSetConstantBuffers(host.camera_slot, 1, game_compute_camera.GetAddressOf());
      native->CSSetShaderResources(host.depth_slot, 1, game_compute_depth.GetAddressOf());
      native->CSSetUnorderedAccessViews(0, 1, game_compute_output.GetAddressOf(), &KEEP_COUNT);
    }
    if (runtime.drawn) {
      // The Debug View's Screen-Space AO (rt_debug reads it as the picture's share of the bridge's size).
      rt_scene::KeepDebugAmbient(native, objects.view.Get(), whole_view ? static_cast<float>(depth_desc.Width) / static_cast<float>(view_size[0]) : 1.f);
      static std::atomic_bool logged = false;
      if (!logged.exchange(true)) {
        renodx::utils::log::i(std::format("[Total War] First run: GT-VBAO at sun draw {:08X} (t{}, {} x {}): {}.", draw.shader_hash, draw.ao_slot, size[0],
                                          size[1], (shared ? "from the Light Bounce's march" : "no AO pass of the game's this frame")));
      }
    }
  }
  if (runtime.drawn) {
    native->PSSetShaderResources(draw.ao_slot, 1, runtime.objects.view.GetAddressOf());
  }
  return {};
};

}  // namespace internal

// Every present, after the settings: `wanted`: GT-VBAO in the next frame (chosen, and neither the rays' AO nor the paths' in
// its place). Off, or drawn in the game's pass again: the texture's memory back.
inline void Update(bool wanted) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (!wanted || internal::GamePassHasIt()) {
    runtime.objects = {};
  }
  runtime.wanted = wanted;
  runtime.game_pass_ran = false;
  runtime.tried = false;
  runtime.drawn = false;
  runtime.game_view.Reset();
}

// Whether two views (null: false) are of one texture: the game may have a view of its AO for each shader.
inline bool SameTexture(ID3D11ShaderResourceView* first, ID3D11ShaderResourceView* second) {
  if (first == nullptr || second == nullptr) return false;
  if (first == second) return true;
  ComPtr<ID3D11Resource> first_texture;
  ComPtr<ID3D11Resource> second_texture;
  first->GetResource(first_texture.GetAddressOf());
  second->GetResource(second_texture.GetAddressOf());
  return first_texture == second_texture;
}

// A reader of the game's AO beside the sun draws, after them (ao_readers.hpp): ours at `slot` in place of the game's view there
// when it is of the texture the sun draws had (bind it again after the draw), else null (nothing changed).
inline ComPtr<ID3D11ShaderResourceView> BindAtReader(ID3D11DeviceContext* native, UINT slot) {
  auto& runtime = internal::runtime;
  const std::shared_lock lock(runtime.mutex);
  if (!runtime.drawn) return {};
  ComPtr<ID3D11ShaderResourceView> game_ao;
  native->PSGetShaderResources(slot, 1, game_ao.GetAddressOf());
  if (!SameTexture(game_ao.Get(), runtime.game_view.Get())) return {};
  native->PSSetShaderResources(slot, 1, runtime.objects.view.GetAddressOf());
  return game_ao;
}

// `sun_draws`: the addon's (kept while installed), those with an ao_slot. Before renodx::mods::shader::Use (a pass whose draw a
// replacement leaves out stops the callbacks after it) and so before every other sun draw hook but one that keeps the game's own
// AO view (Warhammer III's OnSunDrawGuides: that one first): rt_scene's, the AO filter's (it then filters ours).
inline void Install(const Host& host, std::span<const light_bounce::SunDraw> sun_draws) {
  {
    const std::unique_lock lock(internal::runtime.mutex);
    internal::runtime.host = host;
  }
  for (const uint32_t shader_hash : host.game_passes) {
    renodx::utils::command_action::Register(
        internal::OnGamePass, {.shader_hash = shader_hash,
                               .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW | renodx::utils::command_action::COMMAND_TYPE_DISPATCH});
  }
  for (const light_bounce::SunDraw& draw : sun_draws) {
    if (draw.ao_slot == UINT_MAX) continue;
    renodx::utils::command_action::Register(
        internal::OnSunDrawSlot, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
    renodx::utils::command_action::Register(
        internal::OnSunDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
  }
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (runtime.objects.device.Get() != native) return;
  runtime.objects = {};
  runtime.drawn = false;
  runtime.game_view.Reset();
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(internal::OnGamePass);
  renodx::utils::command_action::Unregister(internal::OnSunDrawSlot);
  renodx::utils::command_action::Unregister(internal::OnSunDraw);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.wanted = false;
  runtime.drawn = false;
  runtime.game_view.Reset();
  runtime.objects = {};
}

}  // namespace twattila::ao_at_sun
