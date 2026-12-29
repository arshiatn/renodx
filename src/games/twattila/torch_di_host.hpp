/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Path-Traced Torch Light's host half on the 64-bit port (torch_di.hpp is its core, design d_s8_1205.md 3.2-3.6): the
// light-draw state, asked by each trace request (rt_core.hpp Host::torch_di_ask) and fed every point-light draw (the 40
// light shaders, any view: a lowdef one in any view stops the next asks) under the ray tracing's lock. With real torches also at
// the end of the main view's sun draws, before the light draws (OnSunEnd). With the sun in the torches' memory (rt_core.hpp
// SUN_IN_MEMORY) the request goes out before the main view's first sun draw (OnFirstSunDraw), which takes the sun's share out of it.

#include <windows.h>

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string_view>
#include <utility>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./anti_aliasing.hpp"
#include "./bound_slots.hpp"
#include "./compute_bindings.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_history.hpp"
#include "./light_bounce.hpp"
#include "./object_motion.hpp"
#include "./output_bindings.hpp"
#include "./pass_timing.hpp"
#include "./rt_scene.hpp"
#include "./surface_export.hpp"
#include "./torch_di.hpp"

namespace twattila::torch_di_host {

using Microsoft::WRL::ComPtr;

namespace internal {
static torch_di::State state;

// RecordSurface's own (tests only).
struct RecordObjects {
  std::shared_mutex mutex;  // not `state`'s: a trace is asked for under that one
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11ComputeShader> pack;
  ComPtr<ID3D11Buffer> constants;
  bool said = false;

  void Release() {
    device.Reset();
    pack.Reset();
    constants.Reset();
  }
};
static RecordObjects record_objects;

// What the main view's last sun draw had bound (OnSunDraw), until the next command that is none (OnSunEnd).
struct SunBindings {
  std::shared_mutex mutex;
  struct Bindings {
    ComPtr<ID3D11DeviceContext> context;  // null: nothing due
    ComPtr<ID3D11RenderTargetView> light;
    ComPtr<ID3D11DepthStencilView> depth;
    std::array<ComPtr<ID3D11ShaderResourceView>, 3> channels;
    D3D11_VIEWPORT viewport = {};
  } bound;
};
static SunBindings sun_bindings;

inline torch_di::SetViews SharedViews() {
  const auto& bridge = dlaa_bridge::bridge;
  return {.light_surface = bridge.rt_light_surface.uav.Get(),
          .di_light_uavs = {bridge.rt_di_light[0].uav.Get(), bridge.rt_di_light[1].uav.Get()},
          .di_light_views = {bridge.rt_di_light[0].srv.Get(), bridge.rt_di_light[1].srv.Get()},
          .sun_share_uavs = {bridge.rt_sun_share.uav.Get(), bridge.rt_sun_share_tint.uav.Get()},
          .light_surface_view = bridge.rt_light_surface.srv.Get()};
}

// What both places of the frame's pass hand on.
inline torch_di::LightDraw DrawOf(uint64_t frame, bool asked, ID3D11Resource* trace_depth) {
  const auto render_size = rt_scene::TW_HOST.render_size();
  return {.frame = frame, .asked = asked, .render_width = render_size[0], .render_height = render_size[1],
          // The ambient occlusion pass's depth: the game's copy of the depth-stencil the lights test. No draw writes its
          // stencil between that copy and the lights (12-21: 0 of 2066 draws in 34 frame traces, night and day, skinned
          // units, SSAO on and off; both stencils equal at every pixel of 24 dumped 4K frames).
          .stencil_copy = trace_depth, .stencil_copy_of = anti_aliasing::DepthCopySource(trace_depth)};
}
inline dlaa_bridge::DiRequest RequestOf(const torch_di::LightDraw& draw, uint32_t di_flags) {
  return {.frame = static_cast<uint32_t>(draw.frame), .width = draw.render_width, .height = draw.render_height, .di_flags = di_flags};
}

// The frame's pass at a light draw (`shader_hash`), at a sun draw (`sun_draw`), or at the sun draws' end (neither).
inline void RunPass(reshade::api::command_list* cmd_list, uint32_t shader_hash, const light_bounce::SunDraw* sun_draw = nullptr) {
  const bool on = rt_scene::TorchDiLightDraw(
      cmd_list, shader_hash != 0u, [&](ID3D11DeviceContext* native, uint64_t frame, bool asked, const rt_scene::SunShare& sun, torch_pair::TorchLight light,
                                       ID3D11Resource* trace_depth, const auto& trace_di, const auto& time_part) {
        // RENODX_TW_DI_LIVE_STENCIL=1 (a test switch, off): where the game made no copy (its own SSAO off), the light draws'
        // stencil read where it lies instead of through a copy of ours.
        static const bool live_stencil = [] {
          std::array<char, 2> value = {};
          return GetEnvironmentVariableA("RENODX_TW_DI_LIVE_STENCIL", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '1';
        }();
        // What is half see-through borrows the two parts apart (borrowed_ground.hpp).
        static const bool parts = surface_export::BorrowAsked();
        torch_di::LightDraw draw = DrawOf(frame, asked, trace_depth);
        draw.parts = parts;
        draw.shader_hash = shader_hash;
        draw.main_view = frame_history::MainViewport(native);
        draw.sun_asked = sun.asked;
        draw.sun_checks = sun.checks;
        if (sun_draw != nullptr) {
          draw.low_definition = sun_draw->low_definition;
          draw.channel_slot = sun_draw->gbuffer_slot;
        }
        draw.torch_real = rt_scene::internal::TorchReal();
        draw.sun_end = (shader_hash == 0u);
        draw.light = light;
        draw.live_stencil = live_stencil;
        const auto run = [&](const torch_di::SetViews& set, const auto& request_di, const auto& mark_pass) {
          if (sun_draw != nullptr) return torch_di::OnSunDraw(&internal::state, native, draw, set, request_di, mark_pass);
          return torch_di::OnLightDraw(&internal::state, native, draw, set, request_di, mark_pass);
        };
        // The copy, the clears, the pack, the sun's share and the composite always run: the frame's torches are dark already (as
        // RecordSurface below), and last frame's share would stand.
        const PredicateOff predicate_off(native);
        return run(
            SharedViews(),
            [&](uint32_t di_flags) {
              dlaa_bridge::DiRequest request = RequestOf(draw, di_flags);
              // The sky in this memory is this frame's: the cube of this very draw, which the Light Bounce behind it then finds copied.
              if (sun_draw != nullptr && sun_draw->sky_slot != UINT_MAX && (di_flags & dlaa_bridge::RT_DI_SUN) != 0u) {
                ComPtr<ID3D11ShaderResourceView> sky;
                native->PSGetShaderResources(sun_draw->sky_slot, 1, sky.GetAddressOf());
                if (rt_scene::internal::TakeSkyPicture(native, sky.Get())) {
                  request.environment_size = rt_scene::internal::runtime.environment_side;
                  request.environment_count = rt_scene::internal::runtime.environment_count;
                }
              }
              return trace_di(request);
            },
            [&](const char* name) {
              // The profile's part timer (design 5.8): the own copy and the clears + pack, not the composite (GPU bars).
              struct TimedPass {
                pass_timing::OwnPass mark;
                decltype(time_part(false)) part;
              };
              const std::string_view pass = name;
#if defined(RENODX_TW_TRACED_GI_FORM)
              if (pass == "rt_di_composite") {
                light_bounce::TorchesJoinLight(native);
              }
#endif
              return TimedPass{.mark = pass_timing::OwnPass(native, name, pass_timing::Stage::NONE),
                               .part = time_part(pass == "rt_di_depth_copy" || pass == "rt_di_clears_pack")};
            });
      });
  if (!on) {
    // Off (the row, Ray Reconstruction, the set): the copy of the depth-stencil and the light draws seen go with it.
    const std::unique_lock lock(internal::state.mutex);
    if (internal::state.objects.device != nullptr) {
      torch_di::Release(&internal::state);
    }
  }
}
}  // namespace internal

constexpr auto OnLightDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  internal::RunPass(command.cmd_list, command.matched_shader_hash);
  return {};
};

// A sun draw (pre), after rt_scene's own hook (it writes the frame's sun) and before the screen-space shadows' (it binds what the sun
// draw reads at t49): the torches' memory with the sun in it, asked before the main view's first one.
constexpr auto OnFirstSunDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (rt_scene::internal::SunInMemory()) {
    internal::RunPass(command.cmd_list, 0u, std::addressof(command.template GetCallbackData<T>()));
  }
  return {};
};

// Attila's full-screen draws of its unlit model (ps30_ulm_*) without the game's MSAA, among its sun draws and no light_bounce::SunDraw:
// they replace the light where the stencil says unlit, which no torch lights, and one stood between two sun draws in 1 of 305 frame
// traces (12-23), so the sun draws' end is not there. After the last of them nothing writes the light buffer before the torch draws
// (0 of the 40 traces with torches).
constexpr std::array<uint32_t, 6> UNLIT_SUN_SHADERS = {0x038990B2, 0x1427E095, 0x2098F7F4, 0x6EDF51B5, 0xB6D280AF, 0xD54F2D3F};

// A sun draw (pre): with real torches its main view's bindings are kept for the pass at the sun draws' end.
constexpr auto OnSunDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!rt_scene::internal::TorchReal()) return {};
  auto* native = rt_scene::internal::NativeContext(command.cmd_list);
  if (native == nullptr || !frame_history::MainViewport(native)) return {};
  internal::SunBindings::Bindings bound = {.context = native};
  native->OMGetRenderTargets(1, bound.light.GetAddressOf(), bound.depth.GetAddressOf());
  BoundSlots<ID3D11ShaderResourceView, std::tuple_size_v<decltype(bound.channels)>> channels;
  native->PSGetShaderResources(command.template GetCallbackData<T>().gbuffer_slot, static_cast<UINT>(channels.size()), channels.data());
  std::ranges::copy(channels, bound.channels.begin());
  UINT viewport_count = 1;
  native->RSGetViewports(&viewport_count, &bound.viewport);
  {
    const std::unique_lock lock(internal::sun_bindings.mutex);
    internal::sun_bindings.bound = std::move(bound);
  }
  light_bounce::internal::sun_end_due.store(true, std::memory_order_relaxed);
  return {};
};

// light_bounce::internal::SunEnd: before the first command after the main view's sun draws, the pass with the last one's bindings;
// the game's go back, its views of the two textures bound here too (D3D11 drops a view of a texture bound as a target).
inline void OnSunEnd(reshade::api::command_list* cmd_list, uint32_t pixel_shader) {
  auto* native = rt_scene::internal::NativeContext(cmd_list);
  if (native == nullptr) return;
  if (std::ranges::find(UNLIT_SUN_SHADERS, pixel_shader) != UNLIT_SUN_SHADERS.end() && frame_history::MainViewport(native)) return;
  internal::SunBindings::Bindings bound;
  {
    const std::unique_lock lock(internal::sun_bindings.mutex);
    if (internal::sun_bindings.bound.context.Get() != native) return;
    std::swap(bound, internal::sun_bindings.bound);
    light_bounce::internal::sun_end_due.store(false, std::memory_order_relaxed);
  }
  if (bound.light == nullptr || bound.depth == nullptr) return;
  ComPtr<ID3D11Resource> light;
  bound.light->GetResource(light.GetAddressOf());
  ComPtr<ID3D11Resource> depth;
  bound.depth->GetResource(depth.GetAddressOf());
  const PredicateOff predicate_off(native);
  const std::array game_reads = {light_bounce::internal::ViewsOf(native, light.Get()), light_bounce::internal::ViewsOf(native, depth.Get())};
  {
    const OutputsOff outputs_off(native);
    std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_viewports = {};
    auto viewport_count = static_cast<UINT>(game_viewports.size());
    native->RSGetViewports(&viewport_count, game_viewports.data());
    BoundSlots<ID3D11ShaderResourceView, std::tuple_size_v<decltype(bound.channels)>> game_views;
    native->PSGetShaderResources(0, static_cast<UINT>(game_views.size()), game_views.data());

    native->OMSetRenderTargets(1, bound.light.GetAddressOf(), bound.depth.Get());
    native->RSSetViewports(1, &bound.viewport);
    const std::array<ID3D11ShaderResourceView*, 3> channels = {bound.channels[0].Get(), bound.channels[1].Get(), bound.channels[2].Get()};
    native->PSSetShaderResources(0, static_cast<UINT>(channels.size()), channels.data());
    internal::RunPass(cmd_list, 0u);

    native->PSSetShaderResources(0, static_cast<UINT>(game_views.size()), game_views.data());
    native->RSSetViewports(viewport_count, game_viewports.data());
  }
  for (const auto& views : game_reads) {
    for (const auto& view : views) {
      (native->*view.set)(view.slot, 1, view.view.GetAddressOf());
    }
  }
  // The command this stands before may be a draw into the depth, and object_motion.hpp's OnAnyDraw saw it before the request above.
  object_motion::internal::undrawn_depth.store(nullptr, std::memory_order_relaxed);
}

// Host::torch_di_ask: the light draws' verdict. A low-detail draw is logged once a session; no light draw last frame is a
// view without torches, and a failed check has torch_di::OnLightDraw's own line.
inline bool Ask(uint64_t frame, bool torch_real) {
  static bool lowdef_logged = false;
  switch (torch_di::AskRefusal(internal::state, frame, torch_real)) {
    case torch_di::Refusal::NONE:
      return true;
    case torch_di::Refusal::LOWDEF:
      if (!std::exchange(lowdef_logged, true)) {
        renodx::utils::log::i("[Total War] Ray tracing: Path-Traced Torch Light off this frame: a low-detail light draw (logged once).");
      }
      return false;
    case torch_di::Refusal::NO_LIGHT_DRAW:
    case torch_di::Refusal::CHECKS_FAILED:
      return false;
  }
  return false;
}

// Host::torch_sun_ask: the sun draws' verdict.
inline bool AskSun(uint64_t frame) { return torch_di::SunAllowed(internal::state, frame); }

// Host::torch_di_before_bounce: AskOnce at the frame's first sun draw, the one the Light Bounce is traced at.
inline bool PrepareBeforeBounce(ID3D11DeviceContext* native, uint64_t frame, ID3D11Resource* trace_depth, const torch_pair::SunDraw& sun_draw) {
  torch_di::LightDraw draw = internal::DrawOf(frame, true, trace_depth);
  draw.sun_draw = &sun_draw;
  const PredicateOff predicate_off(native);
  bool sent = false;
  const bool lights_back = torch_di::AskOnce(
      &internal::state, native, draw, internal::SharedViews(),
      [&](uint32_t di_flags) {
        sent = rt_scene::internal::RequestDi(native, internal::RequestOf(draw, di_flags), true);
        return sent;
      },
      [&](const char* name) {
        auto& runtime = rt_scene::internal::runtime;
        struct TimedPass {
          pass_timing::OwnPass mark;
          rt_scene::internal::CpuTime part;
        };
        return TimedPass{.mark = pass_timing::OwnPass(native, name, pass_timing::Stage::NONE),
                         .part = rt_scene::internal::CpuTime(runtime.timed ? &runtime.costs.torch_di_part_ticks : nullptr)};
      });
  return sent && !lights_back;
}

// Host::record_surface (a recording's, tests only): the light surface as the light draws' pack writes it (torch_di.hpp), at
// the trace, so every recorded trace has it: with the row off, by day, without a torch in view. With the row on the light
// draws write the same texture again before the DI request.
inline void RecordSurface(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth) {
  auto& objects = internal::record_objects;
  const std::unique_lock lock(objects.mutex);
  const auto& surface = dlaa_bridge::bridge.rt_light_surface;
  if (surface.uav == nullptr) return;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (objects.device != device) {
    objects.Release();
    objects.device = device;
    constexpr D3D11_BUFFER_DESC CONSTANTS = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device->CreateComputeShader(__rt_light_surface.data(), __rt_light_surface.size(), nullptr, objects.pack.GetAddressOf()))
        || FAILED(device->CreateBuffer(&CONSTANTS, nullptr, objects.constants.GetAddressOf()))) {
      objects.pack.Reset();
    }
  }
  const auto channels = anti_aliasing::TraceGbuffer(depth);
  ComPtr<ID3D11Resource> depth_stencil;
  depth->GetResource(depth_stencil.GetAddressOf());
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC STENCIL_VIEW = {.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                            .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> stencil;
  if (objects.pack == nullptr || channels[0] == nullptr || channels[1] == nullptr || channels[2] == nullptr
      || FAILED(device->CreateShaderResourceView(depth_stencil.Get(), &STENCIL_VIEW, stencil.GetAddressOf()))) {
    if (!std::exchange(objects.said, true)) {
      renodx::utils::log::w("[Total War] Ray tracing: a recorded trace has no light surface (no shader, no kept G-buffer of its depth, or no stencil view; "
                            "logged once).");
    }
    return;
  }
  dlaa_bridge::BeforeSharedWrites(native);
  const auto render_size = rt_scene::TW_HOST.render_size();
  const std::array<uint32_t, 4> rect = {render_size[0], render_size[1], 0u, 0u};
  native->UpdateSubresource(objects.constants.Get(), 0, nullptr, rect.data(), 0, 0);
  const PredicateOff predicate_off(native);
  const OutputsOff outputs_off(native);
  const ComputeBindings<4, 1> game(native);
  const std::array<ID3D11ShaderResourceView*, 4> inputs = {channels[0].Get(), channels[1].Get(), channels[2].Get(), stencil.Get()};
  native->CSSetShader(objects.pack.Get(), nullptr, 0);
  native->CSSetConstantBuffers(0, 1, objects.constants.GetAddressOf());
  native->CSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
  native->CSSetUnorderedAccessViews(0, 1, surface.uav.GetAddressOf(), nullptr);
  native->Dispatch((render_size[0] + 7) / 8, (render_size[1] + 7) / 8, 1);
}

// The game's device is going away: the objects made on it go with it (another API's or device's end, a start-up capability
// device's, changes nothing).
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  {
    const std::unique_lock lock(internal::record_objects.mutex);
    if (internal::record_objects.device.Get() == native) {
      internal::record_objects.Release();
    }
  }
  {
    const std::unique_lock lock(internal::sun_bindings.mutex);
    internal::sun_bindings.bound = {};
  }
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.objects.device == native) {
    torch_di::Release(&internal::state);
  }
}

// After rt_scene::InstallSunDraws and before screen_space_shadows::Install (OnFirstSunDraw).
inline void InstallFirstSunDraw(std::span<const light_bounce::SunDraw> sun_draws) {
  for (const light_bounce::SunDraw& draw : sun_draws) {
    if (draw.mirror_view) continue;
    renodx::utils::command_action::Register(
        OnFirstSunDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
  }
}

// After rt_scene's InstallPointLights and InstallPointShadowLights: their hooks bind the trace's mask at the same draws first; and
// before light_bounce::Install, which draws some of `sun_draws` (its own) again itself.
inline void Install(std::span<const light_bounce::SunDraw> sun_draws) {
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  for (const uint32_t shader_hash : rt_scene::POINT_LIGHT_SHADERS) {
    renodx::utils::command_action::Register(
        OnLightDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t shader_hash : rt_scene::POINT_SHADOW_LIGHT_SHADERS) {
    renodx::utils::command_action::Register(
        OnLightDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const light_bounce::SunDraw& draw : sun_draws) {
    renodx::utils::command_action::Register(
        OnSunDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
  }
  light_bounce::internal::sun_end.store(OnSunEnd);
}

// One line at the session's end once a light draw came with the row on (S-S8: the check failures <= the run's loads +
// resizes); the game's exit included, which unloads the add-on with the device alive (no destroy_device).
inline void Uninstall() {
  renodx::utils::command_action::Unregister(OnLightDraw);
  renodx::utils::command_action::Unregister(OnSunDraw);
  renodx::utils::command_action::Unregister(OnFirstSunDraw);
  light_bounce::internal::sun_end_due.store(false);
  {
    const std::unique_lock lock(internal::sun_bindings.mutex);
    internal::sun_bindings.bound = {};
  }
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  {
    const std::unique_lock lock(internal::record_objects.mutex);
    internal::record_objects.Release();
  }
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.any_light_draw) {
    renodx::utils::log::i(std::format("[Total War] Ray tracing: Path-Traced Torch Light: {} light draws failed their checks this session.",
                                      internal::state.check_failures));
  }
  torch_di::Release(&internal::state);
}

}  // namespace twattila::torch_di_host
