/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The scene of the see-through layers' own rays, the add-on's half: each draw of leaves or grass that the game mixes into its picture, streamed once
// more as the game draws it, for the one request of its frame that asks their light (see_through.hpp). They get a scene of their own, made anew in
// every frame from that frame's draws [NV: godot_nvidia 49a825d render_raytracing.h:1059-1060 tlas_transparent; dxvk-remix a437ee8
// rtx_accel_manager.cpp:2491-2590], for the main scene has them a frame late, and its swaying copies have no material.
// [OURS: the corners come from D3D11's stream output into shared buffers; NVIDIA has no form for a D3D11 game that draws first and is traced after.]
// Two buffers, written from their start in every frame. Nobody waits for them longer than for the request that reads them: the game's card waits
// behind each request until the helper has answered it, so a write that comes later runs after the helper's read (dlaa_bridge.hpp Request); where the
// wait is owed or the helper is still opening, BeforeSharedWrites and Opening say so.
// One draw, one surface, one record: draws are never joined. What finds no place is the game's own: the layer's mark says so (LastDrawTaken).

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../utils/command_action.hpp"
#include "../../utils/log.hpp"
#include "../../utils/state.hpp"
#include "./ask_again.hpp"
#include "./dlaa_bridge.hpp"
#include "./drawn_side.hpp"
#include "./frame_trace.hpp"
#include "./rt_material_table.hpp"

namespace twattila::see_through_capture {

using Microsoft::WRL::ComPtr;

// Why a draw is the game's alone.
enum class LeftOut : uint8_t {
  NO_MATERIALS,  // the rays' hits have none now, or none for this draw
  HELPER_BUSY,   // it is still opening and may read the last scene
  NO_VERSION,    // no triangle list, or a vertex shader without a version that brings a hit's values
  NO_ROOM,
  NO_BUFFERS,
  COUNT,
};

namespace internal {

constexpr uint64_t UNUSED_FRAMES = 600;  // as the layers' textures (see_through.hpp)

struct Buffers {
  ComPtr<ID3D11Device> device;
  AskAgain again;
  ComPtr<ID3D11Buffer> corners;
  ComPtr<ID3D11Buffer> values;
  std::array<uint64_t, 2> handles = {};
};

// The draws since the last request.
struct Drawn {
  bool waited = false;  // for the helper's last use of the buffers
  uint32_t corners = 0;
  uint32_t instances = 0;
  std::vector<dlaa_bridge::RtLayerDraw> draws;
  std::vector<dlaa_bridge::RtSurface> surfaces;  // as `draws`
  std::array<uint32_t, static_cast<size_t>(LeftOut::COUNT)> left_out = {};
};

static bool asked = false;
static Buffers buffers;
static Drawn drawn;
static uint32_t generation = 0;
static uint64_t frame = 0;      // presents
static uint64_t last_used = 0;  // the frame of the last draw taken
static bool full_logged = false;
static std::atomic_bool last_taken = false;

// The game's bindings that a stream output of a draw of its changes; put back when it goes.
class KeptBindings {
 public:
  explicit KeptBindings(ID3D11DeviceContext* native) : native_(native) {
    native->SOGetTargets(1, output_.GetAddressOf());
    native->VSGetShader(vertex_shader_.GetAddressOf(), nullptr, nullptr);
    native->GSGetShader(geometry_shader_.GetAddressOf(), nullptr, nullptr);
    native->PSGetShader(pixel_shader_.GetAddressOf(), nullptr, nullptr);
    native->PSSetShader(nullptr, nullptr, 0);
  }
  KeptBindings(const KeptBindings&) = delete;
  KeptBindings& operator=(const KeptBindings&) = delete;
  ~KeptBindings() {
    constexpr UINT APPEND = UINT_MAX;
    native_->SOSetTargets(1, output_.GetAddressOf(), &APPEND);
    native_->VSSetShader(vertex_shader_.Get(), nullptr, 0);
    native_->GSSetShader(geometry_shader_.Get(), nullptr, 0);
    native_->PSSetShader(pixel_shader_.Get(), nullptr, 0);
    native_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  }

 private:
  ID3D11DeviceContext* native_;
  ComPtr<ID3D11Buffer> output_;
  ComPtr<ID3D11VertexShader> vertex_shader_;
  ComPtr<ID3D11GeometryShader> geometry_shader_;
  ComPtr<ID3D11PixelShader> pixel_shader_;
};

// The two shared buffers. False: one could not be made, said once, asked again later.
inline bool HasBuffers(ID3D11DeviceContext* native) {
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (buffers.device != device) {
    buffers = {.device = device};
  }
  if (buffers.values) return true;
  if (buffers.again.Waits(frame)) return false;
  const auto share = [&device](UINT stride, ComPtr<ID3D11Buffer>* buffer, uint64_t* shared) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = dlaa_bridge::RT_LAYER_CORNERS * stride, .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_SHARED};
    ComPtr<IDXGIResource> resource;
    HANDLE handle = nullptr;
    HRESULT result = device->CreateBuffer(&desc, nullptr, buffer->GetAddressOf());
    if (SUCCEEDED(result)) result = buffer->As(&resource);
    if (SUCCEEDED(result)) result = resource->GetSharedHandle(&handle);
    *shared = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle));
    return result;
  };
  Buffers made = {.device = device, .again = buffers.again};
  HRESULT result = share(16, &made.corners, &made.handles[0]);
  if (SUCCEEDED(result)) result = share(dlaa_bridge::RT_VERTEX_VALUE_BYTES, &made.values, &made.handles[1]);
  if (FAILED(result)) {
    if (buffers.again.Failed(frame)) {
      renodx::utils::log::w(std::format("[Total War] See-through layers: no room for the {} MB of their corners (0x{:08X}): blended leaves and grass stay the game's until there is.",
                                        (uint64_t{dlaa_bridge::RT_LAYER_CORNERS} * (16 + dlaa_bridge::RT_VERTEX_VALUE_BYTES)) >> 20, static_cast<uint32_t>(result)));
    }
    return false;
  }
  made.again = {};
  buffers = std::move(made);
  ++generation;
  return true;
}

}  // namespace internal

// Before the game makes its shaders: whether the layers are asked for at all.
inline void Install(bool asked) { internal::asked = asked; }
inline bool Asked() { return internal::asked; }

// Behind a draw of the game's that it mixes into its picture, all bound as for it: takes it into the frame's scene, or tells it left out.
// `clip_to_world`: the main view's (drawn_side.hpp). The caller holds rt_core.hpp's runtime.mutex, and only the game's immediate context comes here.
template <typename Context>
void Capture(Context* command, ID3D11DeviceContext* native, uint32_t vertex_shader, std::span<const float, 16> clip_to_world) {
  using namespace internal;
  auto& surfaces = rt_material::surfaces;
  const auto leave_out = [](LeftOut reason) {
    ++drawn.left_out[static_cast<size_t>(reason)];
    last_taken.store(false, std::memory_order_relaxed);
  };
  if (!surfaces.On() || surfaces.CornersAlone()) return leave_out(LeftOut::NO_MATERIALS);
  if (dlaa_bridge::Opening()) return leave_out(LeftOut::HELPER_BUSY);
  const auto* const shaders = surfaces.ShadersOf(vertex_shader);
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  native->IAGetPrimitiveTopology(&topology);
  const auto& arguments = command->arguments;
  constexpr bool INDEXED = std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::DrawIndexedArguments>;
  uint32_t instance_corners = 0;
  if constexpr (INDEXED) {
    instance_corners = arguments.index_count;
  } else {
    instance_corners = arguments.vertex_count;
  }
  if (shaders == nullptr || !shaders->drawn.output || !shaders->drawn_instances.output || topology != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST || instance_corners % 3 != 0) {
    return leave_out(LeftOut::NO_VERSION);
  }
  const uint32_t instances = arguments.instance_count;
  const uint64_t corners = uint64_t{instance_corners} * instances;
  if (corners == 0) return leave_out(LeftOut::NO_VERSION);
  // D3D11 stops both targets when one is full, so all are asked for before the first is written.
  if (drawn.draws.size() >= dlaa_bridge::RT_LAYER_DRAWS || corners > dlaa_bridge::RT_LAYER_CORNERS - drawn.corners
      || instances > dlaa_bridge::RT_LAYER_INSTANCES - drawn.instances || !surfaces.InstancesFit(instances)) {
    if (!std::exchange(full_logged, true)) {
      renodx::utils::log::w(std::format("[Total War] See-through layers: no room for more in a frame ({} draws, {} corners, {} instances, the next has {} and {}): the others stay the game's (said once).",
                                        drawn.draws.size(), drawn.corners, drawn.instances, corners, instances));
    }
    return leave_out(LeftOut::NO_ROOM);
  }
  if (!dlaa_bridge::bridge.rt_see_through.texture || !HasBuffers(native)) return leave_out(LeftOut::NO_BUFFERS);
  const auto look = surfaces.LookOf(
      native, renodx::utils::state::GetCurrentShaderHash(command->cmd_list, reshade::api::pipeline_stage::pixel_shader, &command->bound_state_cache), shaders->layout);
  if (look.writer == nullptr) return leave_out(LeftOut::NO_MATERIALS);

  ComPtr<ID3D11RasterizerState> rasterizer;
  native->RSGetState(rasterizer.GetAddressOf());
  D3D11_RASTERIZER_DESC rasterizer_desc = {.CullMode = D3D11_CULL_BACK};  // D3D11's without a state
  if (rasterizer) {
    rasterizer->GetDesc(&rasterizer_desc);
  }
  uint32_t flags = 0;
  switch (drawn_side::Of(rasterizer_desc, clip_to_world)) {
    case drawn_side::Side::BOTH:              flags = dlaa_bridge::RT_LAYER_BOTH_SIDES; break;
    case drawn_side::Side::COUNTER_CLOCKWISE: flags = dlaa_bridge::RT_LAYER_COUNTER_CLOCKWISE; break;
    case drawn_side::Side::CLOCKWISE:         break;
  }
  if (!std::exchange(drawn.waited, true)) {
    dlaa_bridge::BeforeSharedWrites(native);
  }
  const auto number = static_cast<uint32_t>(drawn.draws.size());
  const uint32_t first_corner = std::exchange(drawn.corners, drawn.corners + static_cast<uint32_t>(corners));
  drawn.instances += instances;
  drawn.draws.push_back({.first_corner = first_corner, .corners = static_cast<uint32_t>(corners), .first_instance = surfaces.TakeInstances(instances), .flags = flags});
  drawn.surfaces.push_back(surfaces.LayerSurface(look, number, first_corner, instance_corners));
  last_used = frame;

  const KeptBindings kept(native);
  // The draw itself, its triangles into both buffers; then one vertex an instance, as points, for the instances' values.
  const auto stream = [&]<size_t TARGETS>(const rt_material::Surfaces::Streamed& version, const std::array<ID3D11Buffer*, TARGETS>& targets, const std::array<UINT, TARGETS>& offsets,
                                          uint32_t vertices) {
    native->VSSetShader(version.shader.Get(), nullptr, 0);
    native->GSSetShader(version.output.Get(), nullptr, 0);
    native->SOSetTargets(static_cast<UINT>(TARGETS), targets.data(), offsets.data());
    if constexpr (INDEXED) {
      native->DrawIndexedInstanced(vertices, instances, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
    } else {
      native->DrawInstanced(vertices, instances, arguments.first_vertex, arguments.first_instance);
    }
  };
  stream(shaders->drawn, std::array<ID3D11Buffer*, 2>{buffers.corners.Get(), buffers.values.Get()},
         std::array<UINT, 2>{first_corner * 16, first_corner * dlaa_bridge::RT_VERTEX_VALUE_BYTES}, instance_corners);
  native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  stream(shaders->drawn_instances, std::array<ID3D11Buffer*, 1>{surfaces.InstanceValues()},
         std::array<UINT, 1>{drawn.draws.back().first_instance * dlaa_bridge::RT_INSTANCE_VALUE_BYTES}, 1);
  surfaces.WriteConstants(native, *look.writer, drawn.surfaces.back());
  last_taken.store(true, std::memory_order_relaxed);
}

// Whether the scene has the draw that Capture saw last (see_through.hpp Host::in_rays).
inline bool LastDrawTaken() { return internal::last_taken.load(std::memory_order_relaxed); }

// The draws since the last EndScene, for the request that asks their light; valid until then.
inline dlaa_bridge::LayerScene Scene() {
  const auto& drawn = internal::drawn;
  if (frame_trace::Tracing()) {
    const auto left_out = [&drawn](LeftOut reason) { return drawn.left_out[static_cast<size_t>(reason)]; };
    frame_trace::Mark(std::format("see-through layers: {} draws with {} corners and {} instances taken; left out {} without a material, {} while the helper opens, {} without a version, {} without room, {} without buffers",
                                  drawn.draws.size(), drawn.corners, drawn.instances, left_out(LeftOut::NO_MATERIALS), left_out(LeftOut::HELPER_BUSY),
                                  left_out(LeftOut::NO_VERSION), left_out(LeftOut::NO_ROOM), left_out(LeftOut::NO_BUFFERS)));
  }
  return {.corners = internal::buffers.handles[0],
          .values = internal::buffers.handles[1],
          .generation = internal::generation,
          .corner_count = drawn.corners,
          .draws = drawn.draws,
          .surfaces = drawn.surfaces,
          .materials = rt_material::surfaces.LayerRequest()};
}

// Behind the request, answered or not, and at each present: the next draw is the first of a new scene.
inline void EndScene() {
  auto& drawn = internal::drawn;
  drawn.draws.clear();
  drawn.surfaces.clear();
  drawn.left_out = {};
  drawn.corners = 0;
  drawn.instances = 0;
  drawn.waited = false;
}

// At each present. The buffers go long after the last draw: the helper holds its own reference to what it may still read.
inline void OnPresent() {
  ++internal::frame;
  EndScene();
  if (internal::buffers.values && internal::last_used + internal::UNUSED_FRAMES < internal::frame) internal::buffers = {};
}

// With the device.
inline void Release() {
  EndScene();
  internal::buffers = {};
}

}  // namespace twattila::see_through_capture
