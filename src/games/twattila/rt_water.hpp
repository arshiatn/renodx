/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_RT_WATER_HPP_
#define SRC_GAMES_TWATTILA_RT_WATER_HPP_

#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <iterator>
#include <span>
#include <type_traits>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "../../utils/command_action.hpp"
#include "../../utils/log.hpp"
#include "./dlaa_bridge.h"
#include "./rt_material_table.hpp"
#include "./rt_water_plane_gs.h"
#include "./rt_water_river_gs.h"
#include "./rt_water_sea_gs.h"

// The game's water on its way into the rays' scene. The game draws it behind the light, so behind the frame's trace: each draw's triangles and
// constants wait here for the next one, which takes them into its captures (rt_core.hpp Trace). The rays then meet the sheet as it was drawn in the
// frame before. In buffers of its own, not in the captures' corners: later requests of the drawn frame still read those.
namespace twattila::rt_water {

// The most that the recorded frames have: 110,310 corners, the sea's 78,000 with every river and plane, in 27 draws.
constexpr uint32_t MAX_CORNERS = 262144;
constexpr uint32_t MAX_DRAWS = 64;
constexpr uint32_t CORNER_BYTES = 16;

struct Draw {
  uint32_t pixel_shader = 0;  // the game's hash
  uint32_t first_corner = 0;
  uint32_t corners = 0;
};

namespace internal {

using Microsoft::WRL::ComPtr;

struct State {
  ComPtr<ID3D11Device> device;
  std::array<ComPtr<ID3D11GeometryShader>, 3> outputs;  // river, sea, plane: by the pixel shader's input with the world place, less one
  ComPtr<ID3D11Buffer> corners;
  ComPtr<ID3D11Buffer> constants;  // a draw's registers at its number x RT_SURFACE_CONSTANT_BYTES
  std::vector<Draw> draws;
  uint64_t frame = UINT64_MAX;  // theirs
};
static State state;
static std::atomic_bool left_out_logged = false;

inline void SayLeftOut(uint32_t pixel_shader, std::string_view why) {
  if (!left_out_logged.exchange(true, std::memory_order_relaxed)) {
    renodx::utils::log::w(std::format("[Total War] Water in the rays: a draw of {:08X} is left out, {} (said once).", pixel_shader, why));
  }
}

inline bool Prepare(ID3D11Device* device) {
  if (state.device.Get() == device) return state.constants != nullptr;
  state = {};
  state.device = device;
  constexpr D3D11_SO_DECLARATION_ENTRY CORNER = {.SemanticName = "RT_WORLD", .SemanticIndex = 0, .ComponentCount = 4};
  const std::array<std::span<const BYTE>, 3> codes = {__rt_water_river_gs, __rt_water_sea_gs, __rt_water_plane_gs};
  for (size_t index = 0; index < codes.size(); ++index) {
    if (FAILED(device->CreateGeometryShaderWithStreamOutput(codes[index].data(), codes[index].size(), &CORNER, 1, &CORNER_BYTES, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                            nullptr, state.outputs[index].GetAddressOf()))) {
      return false;
    }
  }
  const D3D11_BUFFER_DESC corners = {.ByteWidth = MAX_CORNERS * CORNER_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
  const D3D11_BUFFER_DESC constants = {
      .ByteWidth = MAX_DRAWS * dlaa_bridge::RT_SURFACE_CONSTANT_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
  return SUCCEEDED(device->CreateBuffer(&corners, nullptr, state.corners.GetAddressOf()))
         && SUCCEEDED(device->CreateBuffer(&constants, nullptr, state.constants.GetAddressOf()));
}

}  // namespace internal

// The draw that is about to run, one of the main view's with a water pixel shader (the game draws the sea once more without one, for the depth):
// its triangles and its constants, as bound. `world_input`: the pixel shader's input with the world place.
template <typename Arguments>
inline void Keep(ID3D11DeviceContext* native, const Arguments& arguments, uint32_t pixel_shader, uint32_t world_input, uint64_t frame) {
  using internal::ComPtr;
  constexpr bool INDEXED = std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>;
  auto& state = internal::state;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (world_input == 0 || world_input > state.outputs.size() || !internal::Prepare(device.Get())) return;
  if (state.frame != frame) {
    state.frame = frame;
    state.draws.clear();
  }
  uint32_t count = 0;
  if constexpr (INDEXED) {
    count = arguments.index_count;
  } else {
    count = arguments.vertex_count;
  }
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  native->IAGetPrimitiveTopology(&topology);
  const uint64_t corners = uint64_t{count / 3} * 3 * arguments.instance_count;
  const uint32_t first_corner = (state.draws.empty() ? 0u : (state.draws.back().first_corner + state.draws.back().corners));
  if (corners == 0) return;
  if (topology != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST) {
    internal::SayLeftOut(pixel_shader, "it is no list of triangles");
    return;
  }
  if (corners > MAX_CORNERS - first_corner || state.draws.size() == MAX_DRAWS) {
    internal::SayLeftOut(pixel_shader, "the frame's room for water is full");
    return;
  }

  ComPtr<ID3D11VertexShader> game_vertex_shader;
  ComPtr<ID3D11GeometryShader> game_geometry_shader;
  ComPtr<ID3D11PixelShader> game_pixel_shader;
  ComPtr<ID3D11Buffer> game_output;
  native->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
  native->GSGetShader(game_geometry_shader.GetAddressOf(), nullptr, nullptr);
  native->PSGetShader(game_pixel_shader.GetAddressOf(), nullptr, nullptr);
  native->SOGetTargets(1, game_output.GetAddressOf());

  const UINT offset = first_corner * CORNER_BYTES;
  native->PSSetShader(nullptr, nullptr, 0);
  native->GSSetShader(state.outputs[world_input - 1].Get(), nullptr, 0);
  native->SOSetTargets(1, state.corners.GetAddressOf(), &offset);
  if constexpr (INDEXED) {
    native->DrawIndexedInstanced(arguments.index_count, arguments.instance_count, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
  } else {
    native->DrawInstanced(arguments.vertex_count, arguments.instance_count, arguments.first_vertex, arguments.first_instance);
  }
  native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  if (rt_material::surfaces.WriteWaterConstants(native, pixel_shader, state.constants.Get(),
                                                static_cast<UINT>(state.draws.size()) * dlaa_bridge::RT_SURFACE_CONSTANT_BYTES)) {
    state.draws.push_back({.pixel_shader = pixel_shader, .first_corner = first_corner, .corners = static_cast<uint32_t>(corners)});
  }

  constexpr UINT APPEND = UINT_MAX;
  native->SOSetTargets(1, game_output.GetAddressOf(), &APPEND);
  native->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
  native->GSSetShader(game_geometry_shader.Get(), nullptr, 0);
  native->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
  native->IASetPrimitiveTopology(topology);
}

// What the trace of `frame` takes: the draws since the last one, none of an older scene.
inline std::span<const Draw> DrawsFor(uint64_t frame) {
  const auto& state = internal::state;
  if (state.draws.empty() || (state.frame != frame && state.frame + 1 != frame)) return {};
  return state.draws;
}

inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() == reshade::api::device_api::d3d11 && internal::state.device.Get() == reinterpret_cast<ID3D11Device*>(device->get_native())) {
    internal::state = {};
  }
}

}  // namespace twattila::rt_water

#endif  // SRC_GAMES_TWATTILA_RT_WATER_HPP_
