/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <future>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/hash.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "./dxbc.hpp"
#include "./unreal_meshes.hpp"

// The motion of what the wind moves (leaves, grass, cloth, banners) in Unreal 4 games (4.21 Tales of Arise, 4.23 Expeditions: Rome). Both run
// Epic's form 0: only things that move themselves are drawn into the velocity, so a leaf in the wind on a standing tree has the camera's motion
// alone and smears [NV: DLSS programming guide 3.6.1, "common places to miss ... animated foliage"].
// After the game's own base pass draw of such a mesh, the same draw once more into a target of ours alone: the game's vertex shader with its
// program twice, the second time with last frame's rows of the View (dxbc.hpp AddLastPlace: Epic's own velocity shaders read the same), the
// game's jittered raster, the game's depth read, not written. The game's own draw and targets stay as they are.
// Two uints a pixel: the way to last frame's place in NDC as two 16-bit floats, and the surface's depth. A wall drawn in front of a leaf later
// leaves the leaf's motion there; its depth no longer fits then, and the camera's motion is taken (unreal_motion.hlsli) [OURS OP-214: Epic's
// velocity pass and Unity's object pass come after every opaque draw, where this draw's constants are gone].
// The upscaler's input shader takes the game's velocity where there is one, else this, else the camera's.
// While the world is paused the View goes on saying that last frame was one step ago: a leaf that stands would have motion, so none is given
// while the time stands (Take).
// RENODX_UE_LEAF_MOTION=0: off, for speed and picture tests.
namespace twattila::unreal_motion {

using Microsoft::WRL::ComPtr;

struct Host {
  std::string_view log;  // its lines' beginning
  uint32_t time_row = 0;  // the View's (z, w)
  std::span<const dxbc::LastPlace::Row> view_rows;
  uint32_t jitter_row = 0;
  std::span<const uint8_t> pixel_shader;  // unreal_motion.ps_5_0.hlsl
  bool (*active)() = nullptr;             // an upscaler or DLAA is on
  uint64_t (*frame)() = nullptr;
};

namespace internal {

// A game's vertex shader that moves its mesh by the time or the wind, drawn in the base pass; its version for the motion made on a worker at its
// first draw.
struct MovingShader {
  std::vector<uint8_t> code;
  uint32_t view_slot = 0;
  std::optional<uint32_t> wind_slot;
  std::future<ComPtr<ID3D11VertexShader>> making;
  ComPtr<ID3D11VertexShader> shader;
  bool refused = false;
};

// Whether SpeedTree's wind buffer holds last frame's rows behind this frame's, as Epic's member table says: two frames' buffers of one mesh, read
// back. Until that is seen its leaves keep the camera's motion.
struct WindCheck {
  bool passed = false;
  bool logged = false;
  uint32_t copies = 0;
  uint64_t frame = 0;  // of the last copy; without one, the next try's
  ID3D11Buffer* mesh = nullptr;  // compared only
  std::array<ComPtr<ID3D11Buffer>, 2> staging;
};

struct State {
  std::shared_mutex mutex;
  const Host* host = nullptr;
  std::unordered_map<uint32_t, MovingShader> shaders;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11DepthStencilState> depth_state;
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11ShaderResourceView> view;
  uint64_t frame = UINT64_MAX;                 // `texture`'s
  const ID3D11Resource* scene_depth = nullptr;  // the upscaler's last depth, compared only
  std::optional<float> last_time;
  WindCheck wind;
  bool drawn_logged = false;
  bool paused_logged = false;
};
// Never destroyed: a `making` waits for its worker in its destructor, and at the process's end the worker is gone. Release waits while it lives.
inline State& state = *new State;

// The game's base pass writes at least these.
constexpr size_t BASE_PASS_TARGETS = 4;

// SpeedTree's wind (`WindCheck`): true once its last rows are known to be last frame's.
inline bool WindReady(ID3D11DeviceContext1* context, uint32_t slot, uint64_t frame) {
  WindCheck& check = state.wind;
  constexpr uint64_t RETRY_FRAMES = 600;
  constexpr UINT BYTES = dxbc::WIND_ROWS * 16;
  constexpr size_t HALF = dxbc::WIND_LAST_ROWS * 16;
  ComPtr<ID3D11Buffer> wind;
  UINT first = 0;
  UINT count = 0;
  context->VSGetConstantBuffers1(slot, 1, wind.GetAddressOf(), &first, &count);
  if (!wind) return false;
  D3D11_BUFFER_DESC desc = {};
  wind->GetDesc(&desc);
  if (count < dxbc::WIND_ROWS || desc.ByteWidth < (first * 16) + BYTES) {
    if (!std::exchange(check.logged, true)) {
      renodx::utils::log::w(std::format("{} Leaf motion: SpeedTree's wind buffer has {} bytes, no rows of last frame: its leaves keep the camera's motion.", state.host->log, desc.ByteWidth));
    }
    return false;
  }
  if (check.passed) return true;
  if (check.copies == check.staging.size()) {
    std::array<std::array<uint8_t, BYTES>, 2> rows;
    for (size_t copy = 0; copy < rows.size(); ++copy) {
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (FAILED(context->Map(check.staging[copy].Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) return false;
      std::memcpy(rows[copy].data(), mapped.pData, BYTES);
      context->Unmap(check.staging[copy].Get(), 0);
    }
    const auto now = std::span(rows[0]).first(HALF);
    check.passed = std::ranges::equal(now, std::span(rows[1]).subspan(HALF)) && std::ranges::any_of(now, [](uint8_t byte) { return byte != 0; });
    if (check.passed || !std::exchange(check.logged, true)) {
      renodx::utils::log::i(std::format("{} Leaf motion: SpeedTree's wind buffer, {} bytes: rows 19 to 37 are {}.", state.host->log, desc.ByteWidth,
                                        check.passed ? "the frame before's rows 0 to 18" : "not the frame before's rows 0 to 18, its leaves keep the camera's motion"));
    }
    check.copies = 0;
    check.frame = frame + (check.passed ? 0 : RETRY_FRAMES);
    check.staging = {};
    return check.passed;
  }
  if (check.copies == 0 && frame < check.frame) return false;
  ComPtr<ID3D11Buffer> mesh;
  UINT stride = 0;
  UINT offset = 0;
  context->IAGetVertexBuffers(0, 1, mesh.GetAddressOf(), &stride, &offset);
  if (check.copies == 1 && frame > check.frame + 1) {
    check.copies = 0;  // not drawn in the frame between
  }
  if (check.copies == 1 && (frame == check.frame || mesh.Get() != check.mesh)) return false;
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = BYTES, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  if (FAILED(device->CreateBuffer(&staging_desc, nullptr, check.staging[check.copies].ReleaseAndGetAddressOf()))) return false;
  const D3D11_BOX rows = {.left = first * 16, .top = 0, .front = 0, .right = (first * 16) + BYTES, .bottom = 1, .back = 1};
  context->CopySubresourceRegion(check.staging[check.copies].Get(), 0, 0, 0, 0, wind.Get(), 0, &rows);
  ++check.copies;
  check.frame = frame;
  check.mesh = mesh.Get();
  return false;
}

// After the game's draw: the same once more, its motion alone.
template <typename Context>
void DrawMotion(Context& command, const void*) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  ComPtr<ID3D11DeviceContext1> context;
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE || FAILED(native->QueryInterface(IID_PPV_ARGS(context.GetAddressOf())))) return;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  std::array<ComPtr<ID3D11RenderTargetView>, targets.size()> held;
  ComPtr<ID3D11DepthStencilView> depth_view;
  context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth_view.GetAddressOf());
  // Up to the last one bound: the game's unordered views come after its targets in the same slots.
  UINT target_count = 0;
  for (UINT index = 0; index < targets.size(); ++index) {
    held[index].Attach(targets[index]);
    if (targets[index] != nullptr) target_count = index + 1;
  }
  if (!depth_view || std::ranges::any_of(std::span(targets).first(BASE_PASS_TARGETS), [](const auto* target) { return target == nullptr; })) return;
  ComPtr<ID3D11Resource> depth_resource;
  depth_view->GetResource(depth_resource.GetAddressOf());
  ComPtr<ID3D11HullShader> hull;
  ComPtr<ID3D11GeometryShader> geometry;
  context->HSGetShader(hull.GetAddressOf(), nullptr, nullptr);
  context->GSGetShader(geometry.GetAddressOf(), nullptr, nullptr);
  if (hull || geometry) return;
  const uint64_t frame = state.host->frame();

  const std::unique_lock lock(state.mutex);
  const auto found = state.shaders.find(command.matched_shader_hash);
  if (found == state.shaders.end() || depth_resource.Get() != state.scene_depth) return;
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (state.device != device) {
    if (state.device) return;  // another device's shaders and textures: Release comes first
    state.device = device;
  }
  MovingShader& moving = found->second;
  if (!moving.shader) {
    if (moving.refused) return;
    if (!moving.making.valid()) {
      moving.making = std::async(std::launch::async, [device, code = moving.code, place = dxbc::LastPlace{.view_slot = moving.view_slot,
                                                                                                          .view_rows = state.host->view_rows,
                                                                                                          .jitter_row = state.host->jitter_row,
                                                                                                          .wind_slot = moving.wind_slot}] {
        const std::vector<uint8_t> patched = dxbc::AddLastPlace(code, place);
        ComPtr<ID3D11VertexShader> made;
        if (!patched.empty()) {
          device->CreateVertexShader(patched.data(), patched.size(), nullptr, made.GetAddressOf());
        }
        return made;
      });
    }
    if (moving.making.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    moving.shader = moving.making.get();
    if (!moving.shader) {
      moving.refused = true;
      renodx::utils::log::w(std::format("{} Leaf motion: vs {:08X} can't be given its last place: it keeps the camera's motion.", state.host->log, command.matched_shader_hash));
      return;
    }
  }
  if (moving.wind_slot && !WindReady(context.Get(), *moving.wind_slot, frame)) return;

  if (!state.pixel_shader) {
    const D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_EQUAL};
    if (FAILED(device->CreateDepthStencilState(&desc, state.depth_state.ReleaseAndGetAddressOf()))
        || FAILED(device->CreatePixelShader(state.host->pixel_shader.data(), state.host->pixel_shader.size(), nullptr, state.pixel_shader.GetAddressOf()))) return;
  }
  ComPtr<ID3D11Texture2D> depth;
  if (FAILED(depth_resource.As(&depth))) return;
  D3D11_TEXTURE2D_DESC depth_desc = {};
  depth->GetDesc(&depth_desc);
  D3D11_TEXTURE2D_DESC made = {};
  if (state.texture) {
    state.texture->GetDesc(&made);
  }
  if (made.Width != depth_desc.Width || made.Height != depth_desc.Height) {
    if (depth_desc.SampleDesc.Count != 1 || depth_desc.ArraySize != 1) return;
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = depth_desc.Width,
        .Height = depth_desc.Height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_R32G32_UINT,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
    };
    state.target.Reset();
    state.view.Reset();
    state.frame = UINT64_MAX;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, state.texture.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateRenderTargetView(state.texture.Get(), nullptr, state.target.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(state.texture.Get(), nullptr, state.view.GetAddressOf()))) {
      state.texture.Reset();
      return;
    }
  }
  if (std::exchange(state.frame, frame) != frame) {
    constexpr std::array<float, 4> NONE = {};
    context->ClearRenderTargetView(state.target.Get(), NONE.data());
  }
  if (!std::exchange(state.drawn_logged, true)) {
    renodx::utils::log::i(std::format("{} Leaf motion: {} vertex shaders move by the time or the wind; first drawn: {:08X}, {}x{}.", state.host->log, state.shaders.size(),
                                      command.matched_shader_hash, depth_desc.Width, depth_desc.Height));
  }

  ComPtr<ID3D11VertexShader> game_vertex_shader;
  ComPtr<ID3D11PixelShader> game_pixel_shader;
  ComPtr<ID3D11BlendState> game_blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  ComPtr<ID3D11DepthStencilState> game_depth_state;
  UINT stencil = 0;
  context->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
  context->PSGetShader(game_pixel_shader.GetAddressOf(), nullptr, nullptr);
  context->OMGetBlendState(game_blend.GetAddressOf(), blend_factor.data(), &sample_mask);
  context->OMGetDepthStencilState(game_depth_state.GetAddressOf(), &stencil);
  context->VSSetShader(moving.shader.Get(), nullptr, 0);
  context->PSSetShader(state.pixel_shader.Get(), nullptr, 0);
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
  context->OMSetDepthStencilState(state.depth_state.Get(), 0);
  context->OMSetRenderTargetsAndUnorderedAccessViews(1, state.target.GetAddressOf(), depth_view.Get(), 0, D3D11_KEEP_UNORDERED_ACCESS_VIEWS, nullptr, nullptr);
  const auto& arguments = command.arguments;
  if constexpr (requires { arguments.index_count; }) {
    context->DrawIndexedInstanced(arguments.index_count, arguments.instance_count, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
  } else {
    context->DrawInstanced(arguments.vertex_count, arguments.instance_count, arguments.first_vertex, arguments.first_instance);
  }
  context->OMSetRenderTargetsAndUnorderedAccessViews(target_count, targets.data(), depth_view.Get(), 0, D3D11_KEEP_UNORDERED_ACCESS_VIEWS, nullptr, nullptr);
  context->OMSetDepthStencilState(game_depth_state.Get(), stencil);
  context->OMSetBlendState(game_blend.Get(), blend_factor.data(), sample_mask);
  context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
  context->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
}

constexpr auto OnMovingDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context>
  requires requires { command.arguments.first_instance; }
{
  if (!state.host->active()) return {};
  return {.post_callback = DrawMotion<Context>};
};

// Before the game's shader is made, so that command_action finds its hash when the pipeline comes; the shader itself stays as it is. Wanted: the
// base pass (its outputs hold the surface's axes, TEXCOORD10 and 11) of a mesh the time or the wind moves. Not wanted: characters (the game's
// velocity has them), particle cards, and Epic's velocity shaders, which read last frame's rows themselves.
inline bool OnCreatePipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count, const reshade::api::pipeline_subobject* subobjects) {
  if (device->get_api() != reshade::api::device_api::d3d11) return false;
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    if (subobject.type != reshade::api::pipeline_subobject_type::vertex_shader) continue;
    const auto* desc = static_cast<const reshade::api::shader_desc*>(subobject.data);
    if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    const std::span code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    const uint32_t hash = renodx::utils::hash::ComputeCRC32(code.data(), code.size());
    unreal_meshes::Note(hash, code, state.host->time_row);
    const unreal_meshes::Layout& layout = *unreal_meshes::Find(hash);
    if (!layout.Moves() || layout.skinned || layout.sprite || layout.view_slot == unreal_meshes::NO_SLOT) continue;
    const dxbc::Program program = dxbc::Read(code);
    const auto writes = [&](uint32_t index) {
      dxbc::SignatureElement found;
      return dxbc::FindSignatureElement(
          code, program, "OSGN", [index](const dxbc::SignatureElement& element, uint32_t) { return element.name == "TEXCOORD" && element.index == index; }, &found);
    };
    if (!writes(10) || !writes(11)) continue;
    // The View's rows 0 to 3 turn the world into this frame's picture.
    constexpr uint32_t PICTURE_ROWS = 0b1111;
    uint32_t rows_read = 0;
    bool reads_last_frame = false;
    size_t token_count = 0;
    for (size_t at = 2; at < program.tokens.size(); at += token_count) {
      token_count = dxbc::Length(program.tokens, at);
      if (token_count == 0) break;
      const uint32_t opcode = program.tokens[at] & 0x7FF;
      if (opcode == dxbc::OP_CUSTOMDATA || opcode == dxbc::OP_DCL_CONSTANT_BUFFER) continue;
      const size_t end = at + token_count;
      for (size_t next = dxbc::internal::FirstOperand(program.tokens, at); next < end;) {
        dxbc::Operand operand;
        const size_t length = dxbc::ParseOperand(program.tokens, next, end, &operand);
        if (length == 0) break;
        next += length;
        if (operand.type == unreal_meshes::internal::OPERAND_CONSTANT_BUFFER && operand.index[0] == layout.view_slot && !operand.relative) {
          rows_read |= (operand.index[1] < 4 ? 1u << operand.index[1] : 0u);
          reads_last_frame = reads_last_frame || operand.index[1] == state.host->view_rows.front().last;
        }
      }
    }
    if (rows_read != PICTURE_ROWS || reads_last_frame) continue;
    {
      const std::unique_lock lock(state.mutex);
      MovingShader moving = {.code = {code.begin(), code.end()}, .view_slot = layout.view_slot};
      if (layout.wind_slot != unreal_meshes::NO_SLOT) {
        moving.wind_slot = layout.wind_slot;
      }
      if (!state.shaders.try_emplace(hash, std::move(moving)).second) continue;
    }
    renodx::utils::command_action::Register(OnMovingDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  return false;
}

}  // namespace internal

// What the upscaler reads this frame.
struct Evaluated {
  uint64_t frame = 0;
  float time = 0.f;    // the View's
  bool reset = false;  // no history
  const ID3D11Resource* depth = nullptr;
};

// This frame's motion for the upscaler's input shader; null: the camera's for every leaf (none drawn, no history, or the world stands still).
// Once a frame, from the upscaler's pass.
inline ComPtr<ID3D11ShaderResourceView> Take(const Evaluated& evaluated) {
  using internal::state;
  const std::unique_lock lock(state.mutex);
  if (state.host == nullptr) return nullptr;
  state.scene_depth = evaluated.depth;
  const bool stands = std::exchange(state.last_time, evaluated.time) == evaluated.time;
  if (evaluated.reset || state.frame != evaluated.frame) return nullptr;
  if (stands) {
    if (!std::exchange(state.paused_logged, true)) {
      renodx::utils::log::i(std::format("{} Leaf motion: the world stands still, so do its leaves.", state.host->log));
    }
    return nullptr;
  }
  return state.view;
}

// Each present: without an upscaler the picture goes.
inline void OnPresent() {
  using internal::state;
  if (state.host == nullptr || state.host->active()) return;
  const std::unique_lock lock(state.mutex);
  state.texture.Reset();
  state.target.Reset();
  state.view.Reset();
  state.frame = UINT64_MAX;
  state.last_time.reset();
}

// The device goes.
inline void Release(const ID3D11Device* device) {
  using internal::state;
  const std::unique_lock lock(state.mutex);
  if (state.device.Get() != device) return;
  for (auto& [hash, moving] : state.shaders) {
    moving.making = {};  // waits for its worker
    moving.shader.Reset();
    moving.refused = false;
  }
  state.device.Reset();
  state.pixel_shader.Reset();
  state.depth_state.Reset();
  state.texture.Reset();
  state.target.Reset();
  state.view.Reset();
  state.frame = UINT64_MAX;
  state.scene_depth = nullptr;
  state.last_time.reset();
  state.wind = {};
}

inline void Install(const Host* host) {
  std::array<char, 8> value = {};
  if (GetEnvironmentVariableA("RENODX_UE_LEAF_MOTION", value.data(), static_cast<DWORD>(value.size())) != 0 && std::string_view(value.data()) == "0") {
    renodx::utils::log::i(std::format("{} Leaf motion: off (RENODX_UE_LEAF_MOTION=0).", host->log));
    return;
  }
  internal::state.host = host;
  renodx::utils::pipeline::RegisterOnCreateCallback(internal::OnCreatePipeline);
}

inline void Uninstall() {
  if (internal::state.host == nullptr) return;
  renodx::utils::pipeline::UnregisterOnCreateCallback(internal::OnCreatePipeline);
  renodx::utils::command_action::Unregister(internal::OnMovingDraw);
}

}  // namespace twattila::unreal_motion
