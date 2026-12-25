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
#include <format>
#include <mutex>
#include <shared_mutex>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <embed/shaders.h>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/state.hpp"
#include "./rt_scene.hpp"

// Faster Torch Light: the game draws each torch's and fire's light as a ball of 264 triangles, its back faces without a depth
// test: every pixel in the ball's outline is lit, also walls in front of the ball and ground behind it (0 light, the full price:
// 19 lit pixels a screen pixel near a night city's torches, 29 % of them in reach of their light). Here the same instances draw
// eight-sided flat bodies at each ball's nearest depth, depth test on (torch_body.vs_4_0.hlsl has the published form): what
// stands in front costs nothing. The game's pixel shaders (or our builds of them), stencil, blend and targets stay; past its reach
// a light gives exactly 0, so the picture is the same.
// The draw stays command_action's: its arguments and what is bound for it change, so every other hook of the same draw works on.
namespace twattila::torch_body {

using Microsoft::WRL::ComPtr;

// The lights' vertex shader: a unit ball x the instance's reach + its place.
constexpr uint32_t BALL_VERTEX_SHADER = 0xB742FB5D;

// The first reason a light draw stays the game's ball (NONE: none).
enum class Refusal : uint8_t { NONE,
                               OBJECTS,
                               LAYOUT,
                               TOPOLOGY,
                               RASTERIZER,
                               DEPTH_STATE,
                               OTHER_DEPTH,
                               COUNT };

namespace internal {

using LightLayout = rt_scene::internal::PointLightLayout;

constexpr std::array<std::string_view, static_cast<size_t>(Refusal::COUNT)> REFUSALS = {
    "none", "its objects could not be made", "its instances' layout is not known", "it draws no triangle list", "its rasterizer state is another",
    "its depth or stencil state is another", "its pixel shader reads another depth than it draws over"};

// The published shader's strip (listing 5: corners 7, 0, 6, 1, 5, 2, 4, 3) as the triangle list the game's draw is, all of it
// counter-clockwise: the face the game's state draws of its ball (front faces culled), with that face's stencil test.
constexpr std::array<uint16_t, 18> CORNERS = {7, 0, 6, 6, 0, 1, 6, 1, 5, 5, 1, 2, 5, 2, 4, 4, 2, 3};
constexpr UINT DEPTH_CHANNEL = 3;  // the light shaders' gbuffer_channel_4: the scene's depth

struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11Buffer> corners;
  std::vector<std::pair<LightLayout, ComPtr<ID3D11InputLayout>>> layouts;
  // The game's state and ours made from it (null: not one of its light draws').
  std::vector<std::pair<ComPtr<ID3D11DepthStencilState>, ComPtr<ID3D11DepthStencilState>>> depth_states;
};

// What the draw had bound, until its finalize callback.
struct GameBindings {
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Buffer> indices;
  DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
  UINT index_offset = 0;
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil_reference = 0;
};

struct State {
  std::shared_mutex mutex;
  Objects objects;
  GameBindings game;
  std::array<bool, static_cast<size_t>(Refusal::COUNT)> said = {};
};
static State state;
static const float* row = nullptr;  // Install's

// The flat bodies bound for the light draw bound now, its instances kept by `layout`, and `arguments` made theirs. Anything but NONE:
// nothing changed. state.mutex held.
[[nodiscard]] inline Refusal Bind(ID3D11DeviceContext* native, const LightLayout& layout, renodx::utils::command_action::DrawIndexedArguments* arguments) {
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  auto& objects = state.objects;
  if (objects.device != device) {
    objects = {.device = device};
    constexpr D3D11_BUFFER_DESC DESC = {.ByteWidth = sizeof(CORNERS), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_INDEX_BUFFER};
    constexpr D3D11_SUBRESOURCE_DATA DATA = {.pSysMem = CORNERS.data()};
    if (FAILED(device->CreateVertexShader(__torch_body.data(), __torch_body.size(), nullptr, objects.vertex_shader.GetAddressOf()))
        || FAILED(device->CreateBuffer(&DESC, &DATA, objects.corners.GetAddressOf()))) {
      objects.vertex_shader.Reset();
    }
  }
  if (!objects.vertex_shader) return Refusal::OBJECTS;

  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  native->IAGetPrimitiveTopology(&topology);
  if (topology != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST) return Refusal::TOPOLOGY;

  ComPtr<ID3D11RasterizerState> rasterizer;
  native->RSGetState(rasterizer.GetAddressOf());
  D3D11_RASTERIZER_DESC rasterizer_desc = {.CullMode = D3D11_CULL_BACK};
  if (rasterizer) {
    rasterizer->GetDesc(&rasterizer_desc);
  }
  if (rasterizer_desc.FillMode != D3D11_FILL_SOLID || rasterizer_desc.CullMode != D3D11_CULL_FRONT || rasterizer_desc.FrontCounterClockwise != FALSE
      || rasterizer_desc.DepthBias != 0 || rasterizer_desc.SlopeScaledDepthBias != 0.f) {
    return Refusal::RASTERIZER;
  }

  // The depth tested is the one the pixel shader rebuilds the lit place from.
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11ShaderResourceView> depth_channel;
  native->OMGetRenderTargets(0, nullptr, depth_view.GetAddressOf());
  native->PSGetShaderResources(DEPTH_CHANNEL, 1, depth_channel.GetAddressOf());
  ComPtr<ID3D11Resource> tested;
  ComPtr<ID3D11Resource> read;
  if (depth_view) {
    depth_view->GetResource(tested.GetAddressOf());
  }
  if (depth_channel) {
    depth_channel->GetResource(read.GetAddressOf());
  }
  if (!tested || tested != read) return Refusal::OTHER_DEPTH;

  GameBindings game;
  native->OMGetDepthStencilState(game.depth_state.GetAddressOf(), &game.stencil_reference);
  auto known_state = std::ranges::find(objects.depth_states, game.depth_state, &decltype(objects.depth_states)::value_type::first);
  if (known_state == objects.depth_states.end()) {
    ComPtr<ID3D11DepthStencilState> tested_state;
    D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE};
    if (game.depth_state) {
      game.depth_state->GetDesc(&desc);
    }
    // The game's: no depth test, and a stencil that is only asked. (Its write mask holds ALL: with the test on, ours must not write.)
    const auto only_asks = [](const D3D11_DEPTH_STENCILOP_DESC& face) {
      return face.StencilPassOp == D3D11_STENCIL_OP_KEEP && face.StencilFailOp == D3D11_STENCIL_OP_KEEP;
    };
    if (desc.DepthEnable == FALSE && only_asks(desc.FrontFace) && only_asks(desc.BackFace)) {
      desc.DepthEnable = TRUE;
      desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
      desc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
      desc.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
      desc.BackFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
      if (FAILED(device->CreateDepthStencilState(&desc, tested_state.GetAddressOf()))) return Refusal::OBJECTS;
    }
    known_state = objects.depth_states.insert(objects.depth_states.end(), {game.depth_state, std::move(tested_state)});
  }
  if (!known_state->second) return Refusal::DEPTH_STATE;

  auto known_layout = std::ranges::find(objects.layouts, layout, &decltype(objects.layouts)::value_type::first);
  if (known_layout == objects.layouts.end()) {
    const std::array<D3D11_INPUT_ELEMENT_DESC, 2> elements = {{
        {.SemanticName = "POSITION", .SemanticIndex = rt_scene::POINT_LIGHTS.colour, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .InputSlot = layout.slot,
         .AlignedByteOffset = layout.colour, .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = 1},
        {.SemanticName = "POSITION", .SemanticIndex = rt_scene::POINT_LIGHTS.position, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .InputSlot = layout.slot,
         .AlignedByteOffset = layout.position, .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = 1},
    }};
    ComPtr<ID3D11InputLayout> made;
    if (FAILED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), __torch_body.data(), __torch_body.size(), made.GetAddressOf()))) {
      return Refusal::OBJECTS;
    }
    known_layout = objects.layouts.insert(objects.layouts.end(), {layout, std::move(made)});
  }

  native->VSGetShader(game.vertex_shader.GetAddressOf(), nullptr, nullptr);
  native->IAGetInputLayout(game.layout.GetAddressOf());
  native->IAGetIndexBuffer(game.indices.GetAddressOf(), &game.index_format, &game.index_offset);
  native->VSSetShader(objects.vertex_shader.Get(), nullptr, 0);
  native->IASetInputLayout(known_layout->second.Get());
  native->IASetIndexBuffer(objects.corners.Get(), DXGI_FORMAT_R16_UINT, 0);
  native->OMSetDepthStencilState(known_state->second.Get(), game.stencil_reference);
  state.game = std::move(game);
  arguments->index_count = static_cast<uint32_t>(CORNERS.size());
  arguments->first_index = 0;
  arguments->vertex_offset = 0;
  return Refusal::NONE;
}

// What Bind changed, as the game had it. state.mutex held.
inline void PutBack(ID3D11DeviceContext* native) {
  const GameBindings game = std::exchange(state.game, {});
  native->VSSetShader(game.vertex_shader.Get(), nullptr, 0);
  native->IASetInputLayout(game.layout.Get());
  native->IASetIndexBuffer(game.indices.Get(), game.index_format, game.index_offset);
  native->OMSetDepthStencilState(game.depth_state.Get(), game.stencil_reference);
}

}  // namespace internal

// A light draw, last of its hooks: the others read the game's instances, layout and arguments first.
constexpr auto OnLightDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if constexpr (!std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (*internal::row == 0.f
        || renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::vertex_shader, &command.bound_state_cache) != BALL_VERTEX_SHADER) {
      return {};
    }
    auto* native = rt_scene::internal::NativeContext(command.cmd_list);
    if (native == nullptr) return {};
    const auto layout = rt_scene::internal::BoundLightLayout(native, rt_scene::POINT_LIGHTS);
    const uint32_t ball_indices = command.arguments.index_count;
    const std::unique_lock lock(internal::state.mutex);
    const Refusal refusal = (layout.has_value() ? internal::Bind(native, *layout, &command.arguments) : Refusal::LAYOUT);
    if (auto& said = internal::state.said[static_cast<size_t>(refusal)]; !std::exchange(said, true)) {
      if (refusal == Refusal::NONE) {
        renodx::utils::log::i(std::format("[Total War] Faster Torch Light applied: {} lights as flat bodies of {} indices, the game's balls have {}.",
                                          command.arguments.instance_count, command.arguments.index_count, ball_indices));
      } else {
        renodx::utils::log::w(std::format("[Total War] Faster Torch Light: a light draw (ps {:08X}) stays the game's: {} (said once).",
                                          command.matched_shader_hash, internal::REFUSALS[static_cast<size_t>(refusal)]));
      }
    }
    if (refusal != Refusal::NONE) return {};
    // In finalize: also when a later callback leaves the draw out (a bypass runs no post callback).
    return {.finalize_callback = [](Context& drawn, const void*) {
      if (auto* drawn_native = rt_scene::internal::NativeContext(drawn.cmd_list); drawn_native != nullptr) {
        const std::unique_lock put_back_lock(internal::state.mutex);
        internal::PutBack(drawn_native);
      }
    }};
  }
};

// The game's device is going away: the objects made on it go with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.objects.device.Get() == native) {
    internal::state.objects = {};
    internal::state.game = {};
  }
}

// After every other hook of the point lights' draws (rt_scene's InstallPointLights and InstallPointShadowLights, torch_di_host's
// Install); before a hook that draws the light itself with the arguments bound (it ends the row of hooks: ours would never run behind
// it, and before it its draw takes our body). `row`: Faster Torch Light, kept while installed.
inline void Install(const float* row) {
  internal::row = row;
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  const auto add = [](uint32_t shader_hash) {
    renodx::utils::command_action::Register(
        OnLightDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DRAW_INDEXED});
  };
  std::ranges::for_each(rt_scene::POINT_LIGHT_SHADERS, add);
  std::ranges::for_each(rt_scene::POINT_SHADOW_LIGHT_SHADERS, add, &rt_scene::PointShadowLight::hash);
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(OnLightDraw);
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  const std::unique_lock lock(internal::state.mutex);
  internal::state.objects = {};
  internal::state.game = {};
}

}  // namespace twattila::torch_body
