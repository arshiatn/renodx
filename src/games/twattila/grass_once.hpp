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
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/state.hpp"
#include "./grass_fade.hpp"
#include "./grass_picture.hpp"
#include "./rt_scene.hpp"

// Faster Grass: every blade is in the game's grass meshes twice, front and back, so that a draw that culls shows it from both sides: twice
// the vertices and triangles in the depth pass and again in the colour pass. Here both passes draw each blade once with no face culled:
// the same pixels, half the triangles. The list with each blade once is the ray tracing's (rt_core.hpp ClusterMesh::picture), made when
// a grass mesh first comes into the rays, so this works while they are on.
// [NV: Donut e50042f4 src/render/DrawStrategy.cpp:115: a double-sided material's draws have RasterCullMode::None, in the depth pass
//  as in the G-buffer's. Falcor 2 897e64223 importer_types.cpp:992-1022, 1057-1154: the doubled triangles out. GPU Gems, chapter 7,
//  "Rendering Countless Blades of Waving Grass", 7.3.2: grass drawn with culling off.]
// The game's depth pass writes the stencil by face and lets no back face through (BackFace.StencilFunc NEVER: it culls them anyway): here
// both faces take the front face's test, or every blade seen from its other side is lost.
// The draw stays command_action's: its index list, rasterizer and stencil state and arguments change for the draw alone; what comes
// after it (the rays' capture, the motion's redraw) finds the game's own again.
namespace twattila::grass_once {

using Microsoft::WRL::ComPtr;

namespace internal {

// Why a grass draw stays the game's (NONE: it is ours).
enum class Refusal : uint8_t { NONE, LIST, STATE, OBJECTS, COUNT };
constexpr std::array<std::string_view, static_cast<size_t>(Refusal::COUNT)> REFUSALS = {
    "none", "no mesh has a list with each blade once yet (they come with ray tracing on)", "its buffers or its rasterizer state are others",
    "its objects could not be made"};
// The pictures with grass and without one list after which the log says so: a list comes 3 to 8 pictures after its mesh.
constexpr uint32_t PICTURES_WITHOUT_LIST = 600;

// What the draw had bound, until it is drawn.
struct GameDraw {
  ComPtr<ID3D11Buffer> indices;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT offset = 0;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil_reference = 0;
  renodx::utils::command_action::DrawIndexedArguments arguments;
};

struct State {
  std::mutex mutex;
  ComPtr<ID3D11Device> device;
  // The game's rasterizer state and ours made from it, no face culled (null: not one that culls back faces).
  std::vector<std::pair<ComPtr<ID3D11RasterizerState>, ComPtr<ID3D11RasterizerState>>> rasterizers;
  // The game's depth-stencil state and the one drawn with: its front face's stencil for both faces (the game's own where they are one).
  std::vector<std::pair<ComPtr<ID3D11DepthStencilState>, ComPtr<ID3D11DepthStencilState>>> depth_states;
  // This picture's meshes by Mesh::Key, as their first draw found them (none: the game's own list). Both passes of a picture draw the
  // same triangles: the colour pass tests EQUAL against the depth pass, and a list can come from the rays' worker between the two.
  std::unordered_map<uint64_t, rt_scene::GrassPicture> picture;
  std::optional<GameDraw> game;
  uint32_t pictures_without_list = 0;
  std::array<bool, static_cast<size_t>(Refusal::COUNT)> said = {};
};
static State state;
static const float* row = nullptr;  // Install's
static std::span<const uint32_t> pixel_shaders;  // Install's

// The mesh's own list bound with no face culled, `arguments` made its. Anything but NONE: nothing changed. state.mutex held.
[[nodiscard]] inline Refusal Bind(ID3D11DeviceContext* native, renodx::utils::command_action::DrawIndexedArguments* arguments) {
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  native->IAGetPrimitiveTopology(&topology);
  if (topology != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST) return Refusal::STATE;
  GameDraw game = {.arguments = *arguments};
  native->IAGetIndexBuffer(game.indices.GetAddressOf(), &game.format, &game.offset);
  ComPtr<ID3D11Buffer> vertices;
  UINT stride = 0;
  UINT offset = 0;
  native->IAGetVertexBuffers(0, 1, vertices.GetAddressOf(), &stride, &offset);
  if (!game.indices || !vertices) return Refusal::STATE;

  const grass_picture::Mesh mesh = {.index_buffer = game.indices.Get(), .format = game.format, .index_offset = game.offset, .first_index = arguments->first_index,
                                    .index_count = arguments->index_count, .vertices = vertices.Get(), .stride = stride, .offset = offset,
                                    .base_vertex = arguments->vertex_offset};
  const uint64_t key = mesh.Key();
  auto chosen = state.picture.find(key);
  if (chosen == state.picture.end()) {
    chosen = state.picture.emplace(key, rt_scene::FindGrassPicture(key)).first;
  }
  const auto& picture = chosen->second;
  if (!picture.indices) return Refusal::LIST;

  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (state.device != device) {
    state.device = device;
    state.rasterizers.clear();
    state.depth_states.clear();
  }
  native->RSGetState(game.rasterizer.GetAddressOf());
  auto known = std::ranges::find(state.rasterizers, game.rasterizer, &decltype(state.rasterizers)::value_type::first);
  if (known == state.rasterizers.end()) {
    D3D11_RASTERIZER_DESC desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK, .DepthClipEnable = TRUE};
    if (game.rasterizer) {
      game.rasterizer->GetDesc(&desc);
    }
    ComPtr<ID3D11RasterizerState> both_faces;
    if (desc.CullMode == D3D11_CULL_BACK) {
      desc.CullMode = D3D11_CULL_NONE;
      if (FAILED(device->CreateRasterizerState(&desc, both_faces.GetAddressOf()))) return Refusal::OBJECTS;
    }
    known = state.rasterizers.insert(state.rasterizers.end(), {game.rasterizer, std::move(both_faces)});
  }
  if (!known->second) return Refusal::STATE;

  native->OMGetDepthStencilState(game.depth_state.GetAddressOf(), &game.stencil_reference);
  auto tested = std::ranges::find(state.depth_states, game.depth_state, &decltype(state.depth_states)::value_type::first);
  if (tested == state.depth_states.end()) {
    ComPtr<ID3D11DepthStencilState> one_stencil = game.depth_state;
    D3D11_DEPTH_STENCIL_DESC desc = {};
    if (game.depth_state) {
      game.depth_state->GetDesc(&desc);
    }
    if (desc.StencilEnable != FALSE && std::memcmp(&desc.FrontFace, &desc.BackFace, sizeof(desc.FrontFace)) != 0) {
      desc.BackFace = desc.FrontFace;
      if (FAILED(device->CreateDepthStencilState(&desc, one_stencil.ReleaseAndGetAddressOf()))) return Refusal::OBJECTS;
    }
    tested = state.depth_states.insert(state.depth_states.end(), {game.depth_state, std::move(one_stencil)});
  }

  native->IASetIndexBuffer(picture.indices.Get(), DXGI_FORMAT_R32_UINT, 0);
  native->RSSetState(known->second.Get());
  native->OMSetDepthStencilState(tested->second.Get(), game.stencil_reference);
  arguments->index_count = picture.count;
  arguments->first_index = 0;
  state.game = std::move(game);
  return Refusal::NONE;
}

// What Bind changed, as the game had it, once. state.mutex held.
inline void PutBack(ID3D11DeviceContext* native, renodx::utils::command_action::DrawIndexedArguments* arguments) {
  const auto game = std::exchange(state.game, std::nullopt);
  if (!game.has_value()) return;
  native->IASetIndexBuffer(game->indices.Get(), game->format, game->offset);
  native->RSSetState(game->rasterizer.Get());
  native->OMSetDepthStencilState(game->depth_state.Get(), game->stencil_reference);
  *arguments = game->arguments;
}

}  // namespace internal

// A grass draw, before every other hook of its vertex shader: their callbacks after the draw run after ours and read the game's draw.
constexpr auto OnGrassDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if constexpr (!std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (*internal::row == 0.f) return {};
    // The shaders known to read neither the second normal nor the drawn face.
    if (const uint32_t pixel_shader = renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache);
        pixel_shader != grass_fade::PREFILL_HASH && std::ranges::find(internal::pixel_shaders, pixel_shader) == internal::pixel_shaders.end()) {
      return {};
    }
    auto* native = rt_scene::internal::NativeContext(command.cmd_list);
    if (native == nullptr) return {};
    const uint32_t game_indices = command.arguments.index_count;
    const std::unique_lock lock(internal::state.mutex);
    const internal::Refusal refusal = internal::Bind(native, &command.arguments);
    if (refusal == internal::Refusal::LIST) return {};  // OnPresent's to say
    if (!std::exchange(internal::state.said[static_cast<size_t>(refusal)], true)) {
      if (refusal == internal::Refusal::NONE) {
        renodx::utils::log::i(std::format("[Total War] Faster Grass applied: a mesh of {} indices drawn with {}, both faces shown.", game_indices, command.arguments.index_count));
      } else {
        renodx::utils::log::w(std::format("[Total War] Faster Grass: a grass draw stays the game's: {} (said once).", internal::REFUSALS[static_cast<size_t>(refusal)]));
      }
    }
    if (refusal != internal::Refusal::NONE) return {};
    constexpr auto PUT_BACK = [](Context& drawn, const void*) {
      if (auto* drawn_native = rt_scene::internal::NativeContext(drawn.cmd_list); drawn_native != nullptr) {
        const std::unique_lock put_back_lock(internal::state.mutex);
        internal::PutBack(drawn_native, &drawn.arguments);
      }
    };
    // In finalize too: a later callback that leaves the draw out runs no post callback.
    return {.post_callback = PUT_BACK, .finalize_callback = PUT_BACK};
  }
};

// The picture is over: the next one's first draws choose again.
inline void OnPresent() {
  const std::unique_lock lock(internal::state.mutex);
  auto& state = internal::state;
  if (std::ranges::any_of(state.picture, [](const auto& mesh) { return mesh.second.indices != nullptr; })) {
    state.pictures_without_list = 0;
  } else if (!state.picture.empty() && ++state.pictures_without_list == internal::PICTURES_WITHOUT_LIST) {
    constexpr auto LIST = static_cast<size_t>(internal::Refusal::LIST);
    if (!std::exchange(state.said[LIST], true)) {
      renodx::utils::log::w(std::format("[Total War] Faster Grass: the grass stays the game's: {} (said once).", internal::REFUSALS[LIST]));
    }
  }
  state.picture.clear();
}

// The game's device is going away: the objects made on it go with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.device.Get() == native) {
    internal::state.device.Reset();
    internal::state.rasterizers.clear();
    internal::state.depth_states.clear();
    internal::state.picture.clear();
    internal::state.game.reset();
  }
}

// `shaders`: the grass's vertex shaders; before every other hook of theirs. `pixel_shaders`: its colour passes' (static), none of which reads the
// second normal or the drawn face. `row`: Faster Grass, kept while installed.
inline void Install(std::span<const uint32_t> shaders, std::span<const uint32_t> pixel_shaders, const float* row) {
  internal::row = row;
  internal::pixel_shaders = pixel_shaders;
  rt_scene::KeepGrassPictures();
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  for (const uint32_t shader_hash : shaders) {
    renodx::utils::command_action::Register(
        OnGrassDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DRAW_INDEXED});
  }
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(OnGrassDraw);
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  const std::unique_lock lock(internal::state.mutex);
  internal::state.device.Reset();
  internal::state.rasterizers.clear();
  internal::state.depth_states.clear();
  internal::state.picture.clear();
  internal::state.game.reset();
}

}  // namespace twattila::grass_once
