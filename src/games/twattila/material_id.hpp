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
#include <cstdint>
#include <span>
#include <type_traits>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "./compute_bindings.hpp"
#include "./output_bindings.hpp"
#include "./pass_timing.hpp"

// The frame's lighting models, a byte a pixel: the stencil the game's sun light draws test. Stencil: the game's own, as the
// passes read it that have its targets off (Ray Reconstruction's guides, the Light Bounce's prepare; Rome II's and Thrones' too:
// RENODX_TW_SKIN_STENCIL) [NV: RTXPT's 8-bit shader id in its G-buffer, GBufferBindings.hlsli:30, :41-46, :61-63: read per
// pixel, no copy]. Write: a copy of it, for the Light Bounce's composite alone (light_bounce.hpp material_id_of).
// The add-on marks what each draw is in three bits the game leaves free (InstallMarks), for NRD's material id and for the screen-space
// Light Bounce, which asks whether a surface is lit alike from both sides (light_bounce_planes): the draw knows its material, as
// NRD-Sample's does [NV: TraceOpaque.cs.hlsl:56-59], and one stencil bit written by the vegetation's own draws is how Crysis 3 kept it
// for later passes (GDC 2013). The guides pass hands it on in the normals' fourth channel
// (aa_rr_guides.cs MaterialId), where NRD's own guide holds it too [NV: NRD.hlsli NRD_FrontEnd_PackNormalAndRoughness], and beside it
// the game's own skin bit (material_id.hlsli GUIDE_LIT_BEHIND).
namespace twattila::material_id {

struct State {
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> depth;  // the depth-stencil texture `stencil` and the plane below are of
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> stencil;
  bool multisampled = false;  // that texture (the game's MSAA)
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
  Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
  bool written = false;  // this frame
};
// Only on the thread of the game's sun draws (the immediate context's), as anti_aliasing.hpp's guides.
static State state;

// The marks, above the low four bits, which the game keeps for its lighting model: its reflections' pass asks them for 1 in its
// shader (environment_specular_light.hlsl ps40_standard_lighting_model, `stencil & 15`, else discard; the ray-traced reflections go
// through that draw too), as reflections_blur_y_half does here. Its stencil tests read bits 0 and 1 alone, or ask the whole byte for
// 129 (the ground and buildings, which take decals) or 0, and a marked draw writes neither (eight frames' draws: battles by day, by
// night and at sea, a siege, the campaign).
constexpr UINT MARK_STRAND = 0x10;            // grass, leaves, far trees: NRD's strandMaterialID, lit alike from both sides
constexpr UINT MARK_UNIT = 0x20;              // soldiers and animals
constexpr UINT MARK_STRAND_ONE_SIDED = 0x30;  // branches, cloth (also skinned as a unit): NRD's strandMaterialID, each side its own light
// Cloth and sails that a share of the light goes through: MARK_STRAND_ONE_SIDED, and the unified paths' first surface passes that share
// (material_id.hlsli GUIDE_SHEET). Exactly the draws whose capture is thin (dlaa_bridge.h RT_THIN), and what is drawn on them: a sheet the
// eye sees and the same sheet a ray meets are one material. The game's own grass writes 0x40 too (65): that alone is no mark.
constexpr UINT MARK_SHEET = 0x70;
constexpr UINT TAKES_DECALS = 0x80;
// Who asks for the marks (SetMarks), a bit each. NRD reads every one, the helper's for the rays and the add-on's for the Light Bounce;
// the Light Bounce's Back-Face Rejection asks for MARK_STRAND alone, its history (light_bounce_history.hlsli) for every one.
constexpr uint32_t MARKS_RAYS = 1;
constexpr uint32_t MARKS_LIGHT_BOUNCE = 2;
constexpr uint32_t MARKS_BACKFACE = 4;
constexpr uint32_t MARKS_HISTORY = 8;
static std::atomic_uint32_t marks_wanted = 0;

// A plant's, sheet's or soldier's draw writes its mark (MarkedShader) beside the game's reference, which is put back after it.
constexpr auto OnMarkedDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const uint32_t wanted = marks_wanted.load(std::memory_order_relaxed);
  if (wanted == 0) return {};
  static constexpr auto NATIVE = [](const Context& context) {
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(context.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    return native;
  };
  const T& shader = command.template GetCallbackData<T>();
  const UINT mark = ((shader.sheet_row != nullptr && *shader.sheet_row != 0.f) ? MARK_SHEET : shader.mark);
  if (wanted == MARKS_BACKFACE && mark != MARK_STRAND) return {};
  auto* native = NATIVE(command);
  Microsoft::WRL::ComPtr<ID3D11DepthStencilState> game_state;
  UINT reference = 0;
  native->OMGetDepthStencilState(game_state.GetAddressOf(), &reference);
  // A skinned sail has a unit's mark too, before or after its cloth's, which holds it.
  if (!game_state || (reference & mark) == mark || (reference & TAKES_DECALS) != 0) return {};
  D3D11_DEPTH_STENCIL_DESC desc = {};
  game_state->GetDesc(&desc);
  // Never where the game's own test asks the reference: it would be another test.
  const auto asks_nothing = [](D3D11_COMPARISON_FUNC function) {
    return function == D3D11_COMPARISON_ALWAYS || function == D3D11_COMPARISON_NEVER;
  };
  if (desc.StencilEnable == FALSE || (desc.StencilWriteMask & mark) != mark
      || !asks_nothing(desc.FrontFace.StencilFunc) || !asks_nothing(desc.BackFace.StencilFunc)) {
    return {};
  }
  if (shader.when_written) {
    Microsoft::WRL::ComPtr<ID3D11Buffer> vertices;
    UINT stride = 0;
    UINT offset = 0;
    native->IAGetVertexBuffers(0, 1, vertices.GetAddressOf(), &stride, &offset);
    D3D11_BUFFER_DESC buffer = {};
    if (vertices) {
      vertices->GetDesc(&buffer);
    }
    if (buffer.Usage != D3D11_USAGE_DYNAMIC) return {};
  }
  // Under a branch's mark the grass' own 0x40 goes out: with it the byte would be a sheet's.
  native->OMSetDepthStencilState(game_state.Get(), ((mark == MARK_STRAND_ONE_SIDED) ? (reference & ~(MARK_SHEET ^ mark)) : reference) | mark);
  // `game_reference`: as it was, for a game's own bit among the marks' (the grass' 65 has 0x40). MARK_SHEET is every mark's bits.
  return {.post_data = reinterpret_cast<const void*>(static_cast<uintptr_t>(reference)), .finalize_callback = [](Context& drawn, const void* game_reference) {
    auto* drawn_native = NATIVE(drawn);
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> marked_state;
    UINT marked_reference = 0;
    drawn_native->OMGetDepthStencilState(marked_state.GetAddressOf(), &marked_reference);
    drawn_native->OMSetDepthStencilState(marked_state.Get(), (marked_reference & ~MARK_SHEET) | (static_cast<UINT>(reinterpret_cast<uintptr_t>(game_reference)) & MARK_SHEET));
  }};
};

// A shader whose draws are marked: a vertex shader, or a pixel shader where that one tells more (the ships' sails are
// skinned as soldiers are).
struct MarkedShader {
  uint32_t hash = 0;
  UINT mark = 0;
  const float* sheet_row = nullptr;  // the row that lets light through it (its capture's thin_row): not 0, MARK_SHEET
  bool when_written = false;         // only the draws whose vertices the game writes itself: flags (their capture's thin_when_written)
};

// Before every callback that may draw such a draw itself: none after it would run. `shaders`: static.
inline void InstallMarks(std::span<const MarkedShader> shaders) {
  for (const MarkedShader& shader : shaders) {
    renodx::utils::command_action::Register(
        OnMarkedDraw, {.shader_hash = shader.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &shader);
  }
}

inline void SetMarks(uint32_t asker, bool wanted) {
  if (wanted) {
    marks_wanted.fetch_or(asker, std::memory_order_relaxed);
  } else {
    marks_wanted.fetch_and(~asker, std::memory_order_relaxed);
  }
}

// The stencil of the depth-stencil texture behind `depth` (a sun draw's depth channel), its byte in g. Null: none to read, or the
// texture is not as asked (`multisampled`: the game's MSAA, whose reflections' own shader reads it the same way, 5724C43A t8). D3D11
// binds it only while that texture is no target, read-only in its depth alone (Attila's sun draws): OutputsOff.
inline ID3D11ShaderResourceView* Stencil(ID3D11Device* device, ID3D11ShaderResourceView* depth, bool multisampled = false) {
  if (depth == nullptr) return nullptr;
  Microsoft::WRL::ComPtr<ID3D11Resource> resource;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
  depth->GetResource(resource.GetAddressOf());
  if (FAILED(resource.As(&texture))) return nullptr;
  if (state.device.Get() == device && state.depth == texture) return (state.multisampled == multisampled) ? state.stencil.Get() : nullptr;
  state = {.device = device, .depth = texture};
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  if (desc.Format != DXGI_FORMAT_R24G8_TYPELESS) return nullptr;
  state.multisampled = desc.SampleDesc.Count > 1;
  D3D11_SHADER_RESOURCE_VIEW_DESC stencil = {
      .Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT,
      .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
      .Texture2D = {.MipLevels = 1},
  };
  if (state.multisampled) stencil.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
  if (FAILED(device->CreateShaderResourceView(texture.Get(), &stencil, state.stencil.GetAddressOf()))) return nullptr;
  return (state.multisampled == multisampled) ? state.stencil.Get() : nullptr;
}

#if defined(RENODX_TW_TRACED_GI_FORM)
// This frame's plane over the view's `size` pixels, once a frame: at the first main view's sun draw, where no guides pass
// writes it beside its own. False: no stencil to read.
inline bool Write(ID3D11DeviceContext* native, ID3D11Device* device, ID3D11ShaderResourceView* depth, const std::array<UINT, 2>& size) {
  if (Stencil(device, depth) == nullptr) return false;
  if (state.written) return true;
  if (!state.uav) {
    D3D11_TEXTURE2D_DESC desc = {};
    state.depth->GetDesc(&desc);
    const D3D11_TEXTURE2D_DESC plane = {
        .Width = desc.Width,
        .Height = desc.Height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_R8_UINT,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
    };
    Microsoft::WRL::ComPtr<ID3D11Texture2D> made;
    if (FAILED(device->CreateComputeShader(__aa_rr_guides_material_only.data(), __aa_rr_guides_material_only.size(), nullptr,
                                           state.shader.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateTexture2D(&plane, nullptr, made.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(made.Get(), nullptr, state.srv.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateUnorderedAccessView(made.Get(), nullptr, state.uav.GetAddressOf()))) {
      return false;
    }
  }
  const PredicateOff predicate_off(native);
  const OutputsOff outputs_off(native);
  const ComputeBindings<1, 0> game(native);
  native->CSSetShaderResources(0, 1, state.stencil.GetAddressOf());
  native->CSSetUnorderedAccessViews(0, 1, state.uav.GetAddressOf(), nullptr);
  native->CSSetShader(state.shader.Get(), nullptr, 0);
  const pass_timing::OwnPass mark(native, "aa_rr_guides_material_only", pass_timing::Stage::COMPUTE);
  native->Dispatch((size[0] + 7) / 8, (size[1] + 7) / 8, 1);
  state.written = true;
  return true;
}
#endif

// This frame's plane (null: not written yet): light_bounce::internal::material_id_of.
inline ID3D11ShaderResourceView* View() {
  return state.written ? state.srv.Get() : nullptr;
}

// Every present.
inline void Update() {
  state.written = false;
}

inline void OnDestroyDevice(const ID3D11Device* device) {
  if (state.device.Get() == device) {
    state = {};
  }
}

}  // namespace twattila::material_id
