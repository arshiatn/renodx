/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Light Bounce's screen-space trace denoised by NVIDIA's NRD inside the add-on: only where CMakeLists.txt found its library.
#if defined(RENODX_NRD_D3D11)

#include <d3d11.h>
#include <wrl/client.h>

// nrd/*.hlsl, made by CMakeLists.txt.
#include <light_bounce_nrd_guides.h>
#include <light_bounce_nrd_resolve.h>
#include <light_bounce_nrd_resolve_ms.h>
#include <light_bounce_nrd_texels.h>
#include <light_bounce_nrd_trace.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <string>

#include "./bound_slots.hpp"
#include "./compute_bindings.hpp"
#include "./frame_history.hpp"
#include "./nrd_d3d11.hpp"
#include "./output_bindings.hpp"
#include "./pass_timing.hpp"

namespace twattila::light_bounce {

// REBLUR_DIFFUSE_SH over the trace's grid, resolved at every render pixel [NV: NRD README.md:657, :697-775]: the light and its direction
// (light_bounce_nrd_trace, a pixel shader light_bounce.hpp draws into Targets), then Draw: the guides, NRD, the resolve and, for
// Multi-Bounce, the texels' light. Every texture at the size the view is drawn at, not the screen's (NRD-Sample's: its render
// resolution): another size is another object. On the render thread alone.
class BounceNrd {
 public:
  template <typename T>
  using ComPtr = Microsoft::WRL::ComPtr<T>;

  struct Frame {
    std::array<ID3D11ShaderResourceView*, 4> gbuffer = {};  // the sun draw's channels (light_bounce_gbuffer.hlsli; `msaa`: multisampled)
    ID3D11ShaderResourceView* geometry = nullptr;           // the prepared geometry, every level
    ID3D11ShaderResourceView* stencil = nullptr;            // material_id::Stencil's
    std::array<ID3D11ShaderResourceView*, 3> motion = {};   // object_motion::Targets; none: nothing moved on its own
    bool motion_depth = false;                              // Targets::depth_change
    ID3D11Buffer* camera = nullptr;                         // the sun draw's
    ID3D11Buffer* constants = nullptr;                      // LightBounceConstants
    const frame_history::HistoryCameras* cameras = nullptr;  // null: none this frame, the trace's own light is resolved
    uint32_t index = 0;                                      // frame_history::HistoryNow::frame, every denoiser's
    bool restart = false;                                    // a camera cut
    bool msaa = false;
    bool texels = false;  // Texels() and Surfaces() too
    float units_per_metre = 1.f;
  };

  // For a view of `view` render pixels traced at 1 / `scale` of them, once an object. False: `error` says why; of no use then.
  bool Create(ID3D11Device* device, const std::array<uint32_t, 2>& view, uint32_t scale, std::string* error) {
    view_ = view;
    grid_ = {(view[0] + scale - 1) / scale, (view[1] + scale - 1) / scale};
    quarter_ = scale > 1;
    const auto compute = [&](std::span<const BYTE> code, ComPtr<ID3D11ComputeShader>* shader) {
      return SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader->GetAddressOf()));
    };
    const D3D11_BUFFER_DESC constants = {
        .ByteWidth = sizeof(GuidesConstants),
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    if (FAILED(device->CreatePixelShader(__light_bounce_nrd_trace, sizeof(__light_bounce_nrd_trace), nullptr, trace_.GetAddressOf()))
        || !compute(__light_bounce_nrd_guides, &guides_) || !compute(__light_bounce_nrd_resolve, &resolve_)
        || !compute(__light_bounce_nrd_resolve_ms, &resolve_msaa_) || !compute(__light_bounce_nrd_texels, &texels_pass_)
        || FAILED(device->CreateBuffer(&constants, nullptr, guides_constants_.GetAddressOf()))) {
      *error = "its passes failed";
      return false;
    }
    if (!denoiser_.Create(device, nrd::Denoiser::REBLUR_DIFFUSE_SH, grid_[0], grid_[1], error)) return false;
    constexpr DXGI_FORMAT LIGHT = DXGI_FORMAT_R16G16B16A16_FLOAT;
    view_z_ = denoiser_.Add(nrd::ResourceType::IN_VIEWZ, DXGI_FORMAT_R32_FLOAT);
    normal_roughness_ = denoiser_.Add(nrd::ResourceType::IN_NORMAL_ROUGHNESS, DXGI_FORMAT_R10G10B10A2_UNORM);
    motion_ = denoiser_.Add(nrd::ResourceType::IN_MV, Nrd11::MOTION_FORMAT);
    traced_ = {denoiser_.Add(nrd::ResourceType::IN_DIFF_SH0, LIGHT, true), denoiser_.Add(nrd::ResourceType::IN_DIFF_SH1, LIGHT, true)};
    denoised_ = {denoiser_.Add(nrd::ResourceType::OUT_DIFF_SH0, LIGHT), denoiser_.Add(nrd::ResourceType::OUT_DIFF_SH1, LIGHT)};
    if (view_z_ == nullptr || normal_roughness_ == nullptr || motion_ == nullptr || traced_[0] == nullptr || traced_[1] == nullptr || denoised_[0] == nullptr
        || denoised_[1] == nullptr || !Nrd11::Make(device, view[0], view[1], LIGHT, false, &resolved_) || !Nrd11::Make(device, grid_[0], grid_[1], LIGHT, false, &texels_)
        || !Nrd11::Make(device, grid_[0], grid_[1], DXGI_FORMAT_R10G10B10A2_UNORM, false, &surfaces_)) {
      *error = "its textures failed (no memory)";
      return false;
    }
    return true;
  }

  // The trace's pixel shader and its targets (SV_Target0 and 1), the grid's size.
  ID3D11PixelShader* Trace() const { return trace_.Get(); }
  std::array<ID3D11RenderTargetView*, 2> Targets() const { return {traced_[0]->target.Get(), traced_[1]->target.Get()}; }

  // After the trace, its targets and the game's depth-stencil off the output stage, once a frame. The game's compute bindings are put
  // back. With `error` written NRD won't run on this device; this frame's light is resolved all the same, as the trace left it.
  void Draw(ID3D11DeviceContext* context, const Frame& frame, std::string* error) {
    const PredicateOff predicate_off(context);
    const ComputeBindings<VIEWS, 0, WRITES> game_bindings(context);
    BoundSlots<ID3D11ShaderResourceView, 6> game_inputs;
    BoundSlots<ID3D11Buffer, 3> game_constants;
    context->CSGetShaderResources(GBUFFER_SLOT, static_cast<UINT>(game_inputs.size()), game_inputs.data());
    context->CSGetConstantBuffers(CAMERA_SLOT, static_cast<UINT>(game_constants.size()), game_constants.data());

    const bool screen_motion = frame.cameras != nullptr && std::ranges::any_of(frame.motion, [](const auto* view) { return view != nullptr; });
    GuidesConstants guides = {.screen_motion = (screen_motion ? 1u : 0u), .motion_depth = (frame.motion_depth ? 1u : 0u)};
    if (frame.cameras != nullptr) {
      guides.view_projection = frame.cameras->view_projection;
      guides.previous_view_projection = frame.cameras->previous_view_projection;
      guides.inverse_view_projection = frame.cameras->inverse_view_projection;
    }
    context->UpdateSubresource(guides_constants_.Get(), 0, nullptr, &guides, 0, 0);
    const std::array<ID3D11ShaderResourceView*, 6> inputs = {frame.gbuffer[0], frame.gbuffer[1], frame.gbuffer[2], frame.gbuffer[3], nullptr, frame.geometry};
    const std::array<ID3D11Buffer*, 3> constants = {frame.camera, frame.constants, guides_constants_.Get()};
    context->CSSetShaderResources(GBUFFER_SLOT, static_cast<UINT>(inputs.size()), inputs.data());
    context->CSSetConstantBuffers(CAMERA_SLOT, static_cast<UINT>(constants.size()), constants.data());
    // Nothing of a pass stays bound after it: D3D11 binds null, without an error, for a texture still bound the other way.
    const auto dispatch = [&](const char* name, ID3D11ComputeShader* shader, const std::array<ID3D11ShaderResourceView*, VIEWS>& views,
                              const std::array<ID3D11UnorderedAccessView*, WRITES>& writes, const std::array<uint32_t, 2>& size) {
      const pass_timing::OwnPass mark(context, name, pass_timing::Stage::COMPUTE);
      constexpr std::array<ID3D11ShaderResourceView*, VIEWS> NO_VIEWS = {};
      constexpr std::array<ID3D11UnorderedAccessView*, WRITES> NO_WRITES = {};
      context->CSSetUnorderedAccessViews(0, WRITES, writes.data(), KEEP_COUNTS.data());
      context->CSSetShaderResources(0, VIEWS, views.data());
      context->CSSetShader(shader, nullptr, 0);
      context->Dispatch((size[0] + 7) / 8, (size[1] + 7) / 8, 1);
      context->CSSetUnorderedAccessViews(0, WRITES, NO_WRITES.data(), KEEP_COUNTS.data());
      context->CSSetShaderResources(0, VIEWS, NO_VIEWS.data());
    };
    dispatch("light_bounce_nrd_guides", guides_.Get(), {frame.motion[0], frame.motion[1], frame.motion[2], frame.stencil},
             {view_z_->write.Get(), normal_roughness_->write.Get(), motion_->write.Get()}, grid_);

    bool denoised = false;
    if (frame.cameras != nullptr) {
      nrd11_clock.Tick(frame.index, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count());
      nrd::ReblurSettings settings =
          NrdRadianceSettings(NrdFps(nrd11_clock.SmoothedMs()), denoiser_.FramesSinceReset(frame.index, frame.restart), frame.units_per_metre, quarter_,
                              NRD_LIGHT_SECONDS, NRD_RESOLVED_LOBE_FACTOR);
      // In a day's battle four fifths of the light stand in one texel of seven, and four to seven in ten of those meet no other bright one on
      // their surface within the pre-pass's reach: NVIDIA's own switch for that [NV: NRD 8f54396 NRDSettings.h:338-341], as the helper's rays
      // (rt_d3d12.hpp). NVIDIA's callers keep it on for indirect light (NRD-Sample 30 pixels, RTXPT 15, RTX Remix 50): test/tw_nrd_bounce, part
      // Q, measures both.
      settings.diffusePrepassBlurRadius = 0.f;
      denoised = denoiser_.Run(context, *frame.cameras, frame.index, frame.restart, grid_, frame.units_per_metre, screen_motion, frame.motion_depth, settings, error);
    }
    const auto& light = (denoised ? denoised_ : traced_);
    dispatch(frame.msaa ? "light_bounce_nrd_resolve_ms" : "light_bounce_nrd_resolve", (frame.msaa ? resolve_msaa_ : resolve_).Get(),
             {light[0]->read.Get(), light[1]->read.Get(), view_z_->read.Get()}, {resolved_.write.Get()}, view_);
    if (frame.texels) {
      dispatch("light_bounce_nrd_texels", texels_pass_.Get(), {light[0]->read.Get(), light[1]->read.Get(), view_z_->read.Get(), frame.stencil},
               {texels_.write.Get(), surfaces_.write.Get()}, grid_);
    }
    has_texels_ = frame.texels;

    context->CSSetShaderResources(GBUFFER_SLOT, static_cast<UINT>(game_inputs.size()), game_inputs.data());
    context->CSSetConstantBuffers(CAMERA_SLOT, static_cast<UINT>(game_constants.size()), game_constants.data());
  }

  // The last Draw's light at the render pixels (light_bounce_nrd_resolve).
  const ComPtr<ID3D11ShaderResourceView>& Resolved() const { return resolved_.read; }
  // The last Draw's light at the texels, for the next frame's prepare (null: that Draw left none).
  ID3D11ShaderResourceView* Texels() const { return has_texels_ ? texels_.read.Get() : nullptr; }
  // And their normals and materials (light_bounce_history.hlsli t_history_surface).
  ID3D11ShaderResourceView* Surfaces() const { return has_texels_ ? surfaces_.read.Get() : nullptr; }

  void SetFixedFrameMs(float ms) { denoiser_.fixed_frame_ms = ms; }  // tests
  // Tests: the last Draw's view depth, normals and motion (light_bounce_nrd_guides).
  std::array<ID3D11ShaderResourceView*, 3> Guides() const { return {view_z_->read.Get(), normal_roughness_->read.Get(), motion_->read.Get()}; }
  // Tests: the light NRD takes and the light it gives (IN_DIFF_SH0, OUT_DIFF_SH0), before the resolve.
  std::array<ID3D11ShaderResourceView*, 2> Light() const { return {traced_[0]->read.Get(), denoised_[0]->read.Get()}; }

 private:
  // light_bounce_nrd_guides' b13.
  struct GuidesConstants {
    std::array<float, 16> view_projection = {};
    std::array<float, 16> previous_view_projection = {};
    std::array<float, 16> inverse_view_projection = {};
    uint32_t screen_motion = 0;
    uint32_t motion_depth = 0;
    std::array<uint32_t, 2> padding = {};
  };
  static constexpr UINT VIEWS = 4;
  static constexpr UINT WRITES = 3;
  static constexpr UINT GBUFFER_SLOT = 42;  // light_bounce.hlsli's; t47 the prepared geometry
  static constexpr UINT CAMERA_SLOT = 11;   // then b12 the Light Bounce's constants, b13 the guides'

  std::array<uint32_t, 2> view_ = {};
  std::array<uint32_t, 2> grid_ = {};
  bool quarter_ = false;  // one pixel of four, or fewer, is traced
  bool has_texels_ = false;
  ComPtr<ID3D11PixelShader> trace_;
  ComPtr<ID3D11ComputeShader> guides_;
  ComPtr<ID3D11ComputeShader> resolve_;
  ComPtr<ID3D11ComputeShader> resolve_msaa_;
  ComPtr<ID3D11ComputeShader> texels_pass_;
  ComPtr<ID3D11Buffer> guides_constants_;
  Nrd11 denoiser_;
  const Nrd11::Texture* view_z_ = nullptr;
  const Nrd11::Texture* normal_roughness_ = nullptr;
  const Nrd11::Texture* motion_ = nullptr;
  std::array<const Nrd11::Texture*, 2> traced_ = {};    // IN_DIFF_SH0 and 1
  std::array<const Nrd11::Texture*, 2> denoised_ = {};  // OUT_DIFF_SH0 and 1
  Nrd11::Texture resolved_;
  Nrd11::Texture texels_;
  Nrd11::Texture surfaces_;
};

}  // namespace twattila::light_bounce

#endif  // RENODX_NRD_D3D11
