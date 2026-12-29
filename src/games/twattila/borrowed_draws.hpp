/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "./borrowed_ground.hpp"
#include "./borrowed_light.hpp"
#include "./forward_rows.h"
#include "./frame_history.hpp"
#include "./grass_fade.hpp"
#include "./light_bounce.hpp"
#include "./output_bindings.hpp"
#include "./surface_export.hpp"
#include "./view_share.hpp"

// The draws of the half see-through things (forward_rows.h BLENDED, and LEAF: leaves and grass with Alpha Blend) with the light they borrow from
// the ground: each such draw of the main view runs our build of its pixel shader (borrowed_light.hpp) with the ground's light
// (borrowed_ground.hpp) [NV: RTX Remix a437ee8 rtx_composite.cpp:528-541, composite.comp.slang:519-581: its see-through things take their light in the
// frame's composite, where the solid picture's is ready]. The draw stays the game's: its order, blending, fog and lists. Where there is nothing to borrow
// (no rays' shadows, the game's MSAA, another view) it runs the game's own bytes with the game's own bindings. The campaign map's things borrow as a
// battle's do.
namespace twattila::borrowed_draws {

using Microsoft::WRL::ComPtr;

namespace internal {

struct Runtime {
  std::shared_mutex mutex;
  ComPtr<ID3D11Device> device;  // `builds`'
  // Our builds by their row's place in forward_rows::ROWS, made as the game creates its own shader, on whatever thread it does.
  std::array<ComPtr<ID3D11PixelShader>, forward_rows::ROWS.size()> builds;
};
static Runtime runtime;

// What stood at our places before the draw that runs now.
struct Kept {
  ComPtr<ID3D11PixelShader> shader;
  std::array<ComPtr<ID3D11ShaderResourceView>, borrowed_light::VIEWS> views;
  ComPtr<ID3D11Buffer> constants;
};
static Kept kept;

// What the log has said of a row's draws.
struct Noted {
  bool drawn = false;
  bool lent = false;
};
static std::array<Noted, forward_rows::ROWS.size()> noted;

// The program a draw of `row` borrows light with: from the game's own `code`, then the render scale's patch and the grass's fade, each where the
// game's shader has it. Empty: `code` is not as the record has it. test/tw_forward_light D1 reads this one.
inline std::vector<uint8_t> BorrowingProgram(std::span<const uint8_t> code, const forward_rows::Row& row) {
  std::vector<uint8_t> program = borrowed_light::AddBorrowedLight(code, row);
  if (program.empty()) return program;
  if (auto scaled = view_share::PatchBuild(program, row.hash); !scaled.empty()) {
    program = std::move(scaled);
  }
  if (auto faded = grass_fade::PatchBuild(program, row.hash); !faded.empty()) {
    program = std::move(faded);
  }
  return program;
}

// The game creates a pipeline: our build beside its shader, whose bytes stay as they are. Registered before the render scale's patch and the grass's
// fade, which our build then takes behind the borrowed light: that one is made from the game's own program alone.
inline bool OnCreatePipeline(reshade::api::device* device, reshade::api::pipeline_layout /*layout*/, uint32_t subobject_count,
                             const reshade::api::pipeline_subobject* subobjects) {
  if (device->get_api() != reshade::api::device_api::d3d11) return false;
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    if (subobject.type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
    const auto* desc = static_cast<const reshade::api::shader_desc*>(subobject.data);
    if (desc == nullptr || desc->code == nullptr) continue;
    const std::span<const uint8_t> code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    const auto games = fog_layers::CodeBefore(code);  // the record knows the game's own bytes
    const auto* row = surface_export::FindRow(games);
    if (row == nullptr || row->row_class == forward_rows::RowClass::SOLID) continue;
    // The runtime's own device: our shaders raise no event of ReShade's.
    auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    ComPtr<ID3D11PixelShader>& build = runtime.builds[static_cast<size_t>(row - forward_rows::ROWS.data())];
    {
      const std::unique_lock lock(runtime.mutex);
      if (runtime.device.Get() != native) {
        runtime.builds = {};
        runtime.device = native;
      }
      if (build) continue;  // the game may create a shader again
    }
    const std::vector<uint8_t> borrowing = fog_layers::Patch(BorrowingProgram(games, *row));  // under the fog as the player has it
    ComPtr<ID3D11PixelShader> made;
    if (borrowing.empty() || FAILED(native->CreatePixelShader(borrowing.data(), borrowing.size(), nullptr, made.GetAddressOf()))) {
      renodx::utils::log::w(std::format("[Total War] Borrowed light: shader {:08X} {}: its draws keep the game's light.", row->hash,
                                        (borrowing.empty() ? "is not as its record has it" : "was refused with it")));
      continue;
    }
    const std::unique_lock lock(runtime.mutex);
    if (runtime.device.Get() == native) {
      build = std::move(made);
    }
  }
  return false;
}

// At a draw of `row`'s shader on the immediate context, `game_shader` its pipeline's own: our build and the ground's light bound for it. False:
// nothing to borrow, nothing bound.
inline bool BeforeDraw(ID3D11DeviceContext* native, const forward_rows::Row& row, uint64_t game_shader) {
  if (!frame_history::MainViewport(native)) return false;
  const auto place = static_cast<size_t>(&row - forward_rows::ROWS.data());
  const borrowed_ground::Loan loan = borrowed_ground::Lend(native);
  Kept found;
  ComPtr<ID3D11PixelShader> build;
  if (loan.constants != nullptr) {
    const std::shared_lock lock(runtime.mutex);
    build = runtime.builds[place];
  }
  // Without a render scale MainViewport takes every view before the tone mapper; the ground is the main view's alone.
  D3D11_VIEWPORT viewport = {};
  UINT viewports = 1;
  native->RSGetViewports(&viewports, &viewport);
  bool lent = build != nullptr && viewport.Width == static_cast<float>(loan.size[0]) && viewport.Height == static_cast<float>(loan.size[1]);
  if (lent) {
    native->PSGetShader(found.shader.GetAddressOf(), nullptr, nullptr);
    if (reinterpret_cast<uint64_t>(found.shader.Get()) != game_shader) {
      // [OURS OP-583: exactly the borrowed light in every such draw can not be here, as a draw runs one program and ours writes no motion]
      // A moving draw that writes its motion itself (object_motion.hpp): one that is what its pixels end with keeps that shader. Any other's motion
      // is masked out, the surface behind it keeps its own.
      ComPtr<ID3D11DepthStencilState> state;
      UINT reference = 0;
      D3D11_DEPTH_STENCIL_DESC desc = {.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL};
      native->OMGetDepthStencilState(state.GetAddressOf(), &reference);
      if (state) {
        state->GetDesc(&desc);
      }
      lent = desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ZERO && desc.DepthFunc != D3D11_COMPARISON_EQUAL;
    }
  }
  // No recording has such a draw: the first of each shader, and its first with borrowed light, say in the log how the game draws it.
  if (auto& said = noted[place]; !said.drawn || (lent && !said.lent)) {
    said = {.drawn = true, .lent = lent};
    renodx::utils::log::i(std::format("[Total War] Borrowed light: {} shader {:08X} drawn for the first time, {}: {}.",
                                      (row.row_class == forward_rows::RowClass::LEAF ? "leaf" : "blended"), row.hash,
                                      (lent ? "with the ground's light" : "as the game has it"), OutputState(native)));
  }
  if (!lent) return false;
  native->PSGetShaderResources(borrowed_light::VIEWS_SLOT, borrowed_light::VIEWS, found.views[0].GetAddressOf());
  native->PSGetConstantBuffers(borrowed_light::CONSTANTS_SLOT, 1, found.constants.GetAddressOf());
  native->PSSetShaderResources(borrowed_light::VIEWS_SLOT, borrowed_light::VIEWS, loan.views.data());
  native->PSSetConstantBuffers(borrowed_light::CONSTANTS_SLOT, 1, &loan.constants);
  native->PSSetShader(build.Get(), nullptr, 0);
  kept = std::move(found);
  return true;
}

// Behind that draw: what stood there before. The ground's pictures are written again in the next frame, so none of them stays bound.
inline void AfterDraw(ID3D11DeviceContext* native) {
  std::array<ID3D11ShaderResourceView*, borrowed_light::VIEWS> views = {};
  std::ranges::transform(kept.views, views.begin(), &ComPtr<ID3D11ShaderResourceView>::Get);
  native->PSSetShader(kept.shader.Get(), nullptr, 0);
  native->PSSetShaderResources(borrowed_light::VIEWS_SLOT, borrowed_light::VIEWS, views.data());
  native->PSSetConstantBuffers(borrowed_light::CONSTANTS_SLOT, 1, kept.constants.GetAddressOf());
  kept = {};
}

}  // namespace internal

// A draw of a BLENDED or LEAF row's shader. The callbacks for every draw ran before it, which end the light run (light_bounce.hpp OnRunEnd), and those of its
// vertex shader, which may have bound the motion's build of the pixel shader (object_motion.hpp OnMovingDraw).
constexpr auto OnBorrowingDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = light_bounce::internal::NativeContext(command.cmd_list);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
  if (!internal::BeforeDraw(native, command.template GetCallbackData<T>(), command.matched_stage_state->pipeline.handle)) return {};
  // At finalize, so in the opposite order of the callbacks, and also where a later one leaves the draw out.
  return {.finalize_callback = [](Context& drawn, const void*) { internal::AfterDraw(light_bounce::internal::NativeContext(drawn.cmd_list)); }};
};

inline void Release() {
  internal::kept = {};
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.builds = {};
  internal::runtime.device.Reset();
}

// The game's device is going away: our builds on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const bool ours = [native] {
    const std::shared_lock lock(internal::runtime.mutex);
    return internal::runtime.device.Get() == native;
  }();
  if (ours) {
    Release();
  }
}

// Before view_share::Install and grass_fade::Install (OnCreatePipeline), and before the game creates its shaders.
inline void Install() {
  renodx::utils::pipeline::RegisterOnCreateCallback(internal::OnCreatePipeline);
  for (const auto& row : forward_rows::ROWS) {
    if (row.row_class == forward_rows::RowClass::SOLID) continue;
    renodx::utils::command_action::Register(
        OnBorrowingDraw, {.shader_hash = row.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &row);
  }
}

inline void Uninstall() {
  renodx::utils::pipeline::UnregisterOnCreateCallback(internal::OnCreatePipeline);
  renodx::utils::command_action::Unregister(OnBorrowingDraw);
  Release();
}

}  // namespace twattila::borrowed_draws
