/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// NVIDIA's NRD inside the add-on, on the game's own D3D11 device: only where CMakeLists.txt found its library.
#if defined(RENODX_NRD_D3D11)

#include <d3d11_3.h>
#include <wrl/client.h>

// nrd/*.hlsl, made by CMakeLists.txt.
#include <reblur_temporal_diffuse.h>
#include <reblur_temporal_diffuse_sh.h>
#include <reblur_temporal_specular.h>
#include <reblur_temporal_specular_sh.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "./compute_bindings.hpp"
#include "./frame_history.hpp"
#include "./nrd_settings.hpp"
#include "./output_bindings.hpp"
#include "./pass_timing.hpp"

namespace twattila {

// The frame time of every denoiser's history in the add-on (NrdFrameClock: one a scene), ticked by each with the frame it runs in.
static NrdFrameClock nrd11_clock;

// One REBLUR denoiser of one signal on a D3D11 device of feature level 11_0 (at most 8 write views: REBLUR's diffuse + specular SH
// needs more): the helper's Nrd12 (dlaa_helper/nrd_d3d12.hpp) in D3D11's terms, NRD's own cs_5_0 shaders [NV: NRD 8f54396
// Integration/NRDIntegration.hpp:221], one of them with loads for its gathers (TEMPORAL_BY_LOADS). Every call on the render thread
// (Attila's device is single-threaded). On a lost device each call fails or does nothing: nothing is mapped or read back.
class Nrd11 {
 public:
  template <typename T>
  using ComPtr = Microsoft::WRL::ComPtr<T>;

  // NRD reads and writes its inputs and outputs alike.
  struct Texture {
    ComPtr<ID3D11ShaderResourceView> read;
    ComPtr<ID3D11UnorderedAccessView> write;
    ComPtr<ID3D11RenderTargetView> target;  // a `drawn` one's
  };

  Nrd11() = default;
  Nrd11(const Nrd11&) = delete;
  Nrd11& operator=(const Nrd11&) = delete;
  ~Nrd11() {
    if (instance_ != nullptr) nrd::DestroyInstance(*instance_);
  }

  // The denoiser and its pools at `width` x `height`, once an object. False: `error` says why; the object is of no use then.
  bool Create(ID3D11Device* device, nrd::Denoiser denoiser, uint32_t width, uint32_t height, std::string* error) {
    assert(instance_ == nullptr);
    device_ = device;
    size_ = {width, height};
    // [NV: NRDIntegration.hpp:128-132; its Denoise asks the encoding]: the guides' packing is the headers' (NRD.hlsli).
    const nrd::LibraryDesc& library = *nrd::GetLibraryDesc();
    if (library.versionMajor != NRD_VERSION_MAJOR || library.versionMinor != NRD_VERSION_MINOR
        || library.normalEncoding != nrd::NormalEncoding::R10_G10_B10_A2_UNORM || library.roughnessEncoding != nrd::RoughnessEncoding::LINEAR) {
      *error = "NRD: its library is another one than its headers";
      return false;
    }
    const nrd::DenoiserDesc denoiser_desc = {.identifier = IDENTIFIER, .denoiser = denoiser};
    const nrd::InstanceCreationDesc creation = {.denoisers = &denoiser_desc, .denoisersNum = 1};
    if (nrd::CreateInstance(creation, instance_) != nrd::Result::SUCCESS) {
      *error = "NRD: its instance failed";
      return false;
    }
    const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance_);
    if (desc.constantBufferRegisterIndex != 0 || desc.samplersBaseRegisterIndex != 0 || desc.resourcesBaseRegisterIndex != 0 || desc.samplersNum != SAMPLERS
        || desc.descriptorPoolDesc.perSetTexturesMaxNum > VIEWS || desc.descriptorPoolDesc.perSetStorageTexturesMaxNum > WRITES) {
      *error = "NRD: it needs more slots than D3D11 has";
      return false;
    }
    for (size_t index = 0; index < samplers_.size(); ++index) {
      const D3D11_SAMPLER_DESC sampler = {
          .Filter = (desc.samplers[index] == nrd::Sampler::LINEAR_CLAMP) ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT,
          .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
          .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
          .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
          .MaxAnisotropy = 1,
          .ComparisonFunc = D3D11_COMPARISON_NEVER,
          .MaxLOD = D3D11_FLOAT32_MAX,
      };
      if (FAILED(device->CreateSamplerState(&sampler, samplers_[index].GetAddressOf()))) {
        *error = "NRD: a sampler failed";
        return false;
      }
    }
    constants_data_.resize((desc.constantBufferMaxDataSize + 15u) & ~15u);
    const D3D11_BUFFER_DESC constants = {
        .ByteWidth = static_cast<UINT>(constants_data_.size()),
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    if (FAILED(device->CreateBuffer(&constants, nullptr, constants_.GetAddressOf()))) {
      *error = "NRD: its constants failed";
      return false;
    }
    for (const nrd::PipelineDesc& pipeline : std::span(desc.pipelines, desc.pipelinesNum)) {
      const std::string_view name = pipeline.shaderIdentifier;
      std::span<const BYTE> code(static_cast<const BYTE*>(pipeline.computeShaderDXBC.bytecode), pipeline.computeShaderDXBC.size);
      if (name.starts_with("REBLUR_TemporalAccumulation.")) {
        const auto loads = std::ranges::find(TEMPORAL_BY_LOADS, name, &std::pair<std::string_view, std::span<const BYTE>>::first);
        if (loads == TEMPORAL_BY_LOADS.end()) {
          *error = "NRD: no " + std::string(name) + " without a gather D3D11 does not have";
          return false;
        }
        code = loads->second;
      }
      codes_.push_back(code);
    }
    shaders_.resize(codes_.size());
    const auto pool = [&](std::span<const nrd::TextureDesc> textures, std::vector<Texture>* made) {
      made->resize(textures.size());
      for (size_t index = 0; index < textures.size(); ++index) {
        const uint32_t downsample = textures[index].downsampleFactor;
        if (!Make(device, (width + downsample - 1) / downsample, (height + downsample - 1) / downsample,
                  NRD_FORMATS[static_cast<size_t>(textures[index].format)], false, &(*made)[index])) {
          return false;
        }
      }
      return true;
    };
    if (!pool({desc.permanentPool, desc.permanentPoolSize}, &permanent_) || !pool({desc.transientPool, desc.transientPoolSize}, &transient_)) {
      *error = "NRD: its textures failed (no memory)";
      return false;
    }
    // REBLUR's stabilization reads IN_MV through its write view (REBLUR_TemporalStabilization.cs.hlsl:65), which a D3D11 card may not
    // offer: the format is asked for by itself [Microsoft: D3D11.3 functional spec, typed UAV load].
    D3D11_FEATURE_DATA_D3D11_OPTIONS2 options = {};
    D3D11_FEATURE_DATA_FORMAT_SUPPORT2 format = {.InFormat = MOTION_FORMAT};
    typed_reads_ = SUCCEEDED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS2, &options, sizeof(options))) && options.TypedUAVLoadAdditionalFormats != FALSE
                   && SUCCEEDED(device->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &format, sizeof(format)))
                   && (format.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD) != 0;
    return true;
  }

  // An input or output of the denoiser's (`drawn`: a pixel shader writes it); null: no memory. IN_MV is MOTION_FORMAT and nobody
  // else's: NRD writes and clears it.
  static constexpr DXGI_FORMAT MOTION_FORMAT = DXGI_FORMAT_R16G16B16A16_FLOAT;
  const Texture* Add(nrd::ResourceType type, DXGI_FORMAT format, bool drawn = false) {
    assert(type != nrd::ResourceType::IN_MV || format == MOTION_FORMAT);
    Texture& texture = own_[type];
    return Make(device_.Get(), size_[0], size_[1], format, drawn, &texture) ? &texture : nullptr;
  }

  // Zeros at first, as D3D12's committed textures have (the helper's): D3D11 promises nothing, and REBLUR's specular history reads past
  // the rect, where its own clear at a restart does not reach (NRD: InstanceImpl.cpp GetComputeDispatches).
  static bool Make(ID3D11Device* device, uint32_t width, uint32_t height, DXGI_FORMAT format, bool drawn, Texture* texture) {
    *texture = {};
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = width,
        .Height = height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = format,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = static_cast<UINT>(D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | (drawn ? D3D11_BIND_RENDER_TARGET : 0)),
    };
    ComPtr<ID3D11Texture2D> made;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, made.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(made.Get(), nullptr, texture->read.GetAddressOf()))
        || FAILED(device->CreateUnorderedAccessView(made.Get(), nullptr, texture->write.GetAddressOf()))
        || (drawn && FAILED(device->CreateRenderTargetView(made.Get(), nullptr, texture->target.GetAddressOf())))) {
      return false;
    }
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(context.GetAddressOf());
    const PredicateOff predicate_off(context.Get());
    constexpr UINT ZEROS[4] = {};
    context->ClearUnorderedAccessViewUint(texture->write.Get(), ZEROS);
    return true;
  }

  // Without them REBLUR runs without its stabilization (NRDSettings.h maxStabilizedFrameNum 0).
  bool TypedReads() const { return typed_reads_; }

  // This frame's dispatches, once a frame. `Add`ed inputs hold it in `rect`'s top left part; none of them is bound anywhere for writing.
  // `cameras`: both frames' rows from this frame's eye, without the jitter. `restart`: the history is dropped, as after a frame without a
  // Run and after a failed one. A new rect size continues it. `screen_motion`: IN_MV holds pixels of the rect to where each pixel was
  // last frame, without the jitter; else zeros. `motion_depth`: and its z the view depth there less this frame's. `settings`: made with FramesSinceReset(frame, restart). Pixels past the denoising range (the
  // sky) are not written: the outputs keep there what they held.
  // False: nothing was dispatched. With `error` written the denoiser won't run on this device; without, only this camera is none NRD takes.
  bool Run(ID3D11DeviceContext* context, const frame_history::HistoryCameras& cameras, uint32_t frame, bool restart, const std::array<uint32_t, 2>& rect,
           float units_per_metre, bool screen_motion, bool motion_depth, nrd::ReblurSettings settings, std::string* error) {
    const std::array<uint32_t, 2> last_rect = ((run_.frames == 0) ? rect : last_rect_);
    // Clip units, y up, to shares of the rect, y down.
    const auto shift = [](const std::array<float, 2>& jitter) { return std::array<float, 2>{0.5f * jitter[0], -0.5f * jitter[1]}; };
    nrd::CommonSettings common = {};
    NrdView last = {};
    NrdView view = {};
    // Last frame's camera anew from its rows for places from this frame's eye, never last frame's kept view (NrdCamera): eye 0 for both.
    if (!NrdCamera(cameras.previous_view_projection, {}, shift(cameras.previous_jitter), last_rect[0], last_rect[1], nullptr, &last, &common)
        || !NrdCamera(cameras.view_projection, {}, shift(cameras.jitter), rect[0], rect[1], &last, &view, &common)) {
      return false;
    }
    const uint32_t frames_since_reset = FramesSinceReset(frame, restart);
    NrdCommon({.textures = size_,
               .rect = rect,
               .last_rect = last_rect,
               .units_per_metre = units_per_metre,
               .screen_motion = screen_motion,
               .motion_depth = motion_depth,
               .index = frame,  // one number for every denoiser of a frame [NV: main :3480; RTXPT Sample.cpp:3625] (R-2917)
               .since_reset = frames_since_reset,
               .fixed_ms = fixed_frame_ms},
              &common);
    if (!typed_reads_) {
      settings.maxStabilizedFrameNum = 0;
    }
    failed_ = true;
    const nrd::DispatchDesc* first_dispatch = nullptr;
    uint32_t dispatch_count = 0;
    if (nrd::SetCommonSettings(*instance_, common) != nrd::Result::SUCCESS || nrd::SetDenoiserSettings(*instance_, IDENTIFIER, &settings) != nrd::Result::SUCCESS
        || nrd::GetComputeDispatches(*instance_, &IDENTIFIER, 1, first_dispatch, dispatch_count) != nrd::Result::SUCCESS) {
      *error = "NRD: it refused the frame's settings";
      return false;
    }
    run_ = {.frames = run_.frames + 1, .since_reset = frames_since_reset, .last_frame = frame};
    last_rect_ = rect;
    // A shader at its first use: an instance has some that these settings never dispatch. All before the first dispatch, so that a
    // refused one, or a texture nobody `Add`ed, leaves no half frame.
    const std::span dispatches(first_dispatch, dispatch_count);
    const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance_);
    for (const nrd::DispatchDesc& dispatch : dispatches) {
      for (const nrd::ResourceDesc& item : std::span(dispatch.resources, dispatch.resourcesNum)) {
        if (item.type != nrd::ResourceType::PERMANENT_POOL && item.type != nrd::ResourceType::TRANSIENT_POOL && !own_[item.type].read) {
          *error = "NRD: no texture for " + std::string(nrd::GetResourceTypeString(item.type));
          return false;
        }
      }
      ComPtr<ID3D11ComputeShader>& shader = shaders_[dispatch.pipelineIndex];
      if (!shader && FAILED(device_->CreateComputeShader(codes_[dispatch.pipelineIndex].data(), codes_[dispatch.pipelineIndex].size(), nullptr, shader.GetAddressOf()))) {
        *error = "NRD: shader " + std::string(desc.pipelines[dispatch.pipelineIndex].shaderIdentifier) + " failed";
        return false;
      }
    }
    const PredicateOff predicate_off(context);
    const ComputeBindings<VIEWS, 1, WRITES, SAMPLERS> game_bindings(context);
    context->CSSetConstantBuffers(0, 1, constants_.GetAddressOf());
    for (UINT slot = 0; slot < SAMPLERS; ++slot) context->CSSetSamplers(slot, 1, samplers_[slot].GetAddressOf());
    for (const nrd::DispatchDesc& dispatch : dispatches) {
      const pass_timing::OwnPass timed(context, dispatch.name, pass_timing::Stage::COMPUTE);
      std::array<ID3D11ShaderResourceView*, VIEWS> views = {};
      std::array<ID3D11UnorderedAccessView*, WRITES> writes = {};
      size_t view_count = 0;
      size_t write_count = 0;
      for (const nrd::ResourceDesc& item : std::span(dispatch.resources, dispatch.resourcesNum)) {
        const Texture& texture = (item.type == nrd::ResourceType::PERMANENT_POOL)   ? permanent_[item.indexInPool]
                                 : (item.type == nrd::ResourceType::TRANSIENT_POOL) ? transient_[item.indexInPool]
                                                                                    : own_[item.type];
        if (item.descriptorType == nrd::DescriptorType::TEXTURE) {
          views[view_count++] = texture.read.Get();
        } else {
          writes[write_count++] = texture.write.Get();
        }
      }
      // D3D11 binds null, without an error, for a texture still bound the other way: the last dispatch's views first.
      constexpr std::array<ID3D11ShaderResourceView*, VIEWS> NO_VIEWS = {};
      context->CSSetShaderResources(0, VIEWS, NO_VIEWS.data());
      context->CSSetUnorderedAccessViews(0, WRITES, writes.data(), KEEP_COUNTS.data());
      context->CSSetShaderResources(0, VIEWS, views.data());
      if (!dispatch.constantBufferDataMatchesPreviousDispatch && dispatch.constantBufferDataSize != 0) {
        // The whole buffer is updated: what this pass does not fill is zero.
        std::ranges::fill(constants_data_, uint8_t{0});
        std::ranges::copy(std::span(dispatch.constantBufferData, dispatch.constantBufferDataSize), constants_data_.begin());
        context->UpdateSubresource(constants_.Get(), 0, nullptr, constants_data_.data(), 0, 0);
      }
      context->CSSetShader(shaders_[dispatch.pipelineIndex].Get(), nullptr, 0);
      context->Dispatch(dispatch.gridWidth, dispatch.gridHeight, 1);
    }
    failed_ = false;
    return true;
  }

  // NrdFramesSinceReset, for the settings of the Run of `frame`.
  uint32_t FramesSinceReset(uint32_t frame, bool restart) const { return NrdFramesSinceReset(run_, frame, restart || failed_); }

  // NrdFrame's (tests set it).
  float fixed_frame_ms = 0.f;

 private:
  static constexpr nrd::Identifier IDENTIFIER = 1;
  static constexpr UINT VIEWS = 16;
  static constexpr UINT WRITES = D3D11_PS_CS_UAV_REGISTER_COUNT;  // feature level 11_0's
  static constexpr UINT SAMPLERS = 2;
  // REBLUR's temporal accumulation gathers from a R16_UINT texture, and D3D11 has gather4 for no UINT format: nrd/reblur_temporal.hlsli's, by
  // NRD's name for the shader.
  static constexpr std::array<std::pair<std::string_view, std::span<const BYTE>>, 4> TEMPORAL_BY_LOADS = {{
      {"REBLUR_TemporalAccumulation.cs.hlsl|NRD_SIGNAL=NRD_SIGNAL_DIFF|NRD_MODE=NRD_MODE_RADIANCE", __reblur_temporal_diffuse},
      {"REBLUR_TemporalAccumulation.cs.hlsl|NRD_SIGNAL=NRD_SIGNAL_DIFF|NRD_MODE=NRD_MODE_SH", __reblur_temporal_diffuse_sh},
      {"REBLUR_TemporalAccumulation.cs.hlsl|NRD_SIGNAL=NRD_SIGNAL_SPEC|NRD_MODE=NRD_MODE_RADIANCE", __reblur_temporal_specular},
      {"REBLUR_TemporalAccumulation.cs.hlsl|NRD_SIGNAL=NRD_SIGNAL_SPEC|NRD_MODE=NRD_MODE_SH", __reblur_temporal_specular_sh},
  }};

  ComPtr<ID3D11Device> device_;
  nrd::Instance* instance_ = nullptr;
  std::vector<std::span<const BYTE>> codes_;          // by pipelineIndex
  std::vector<ComPtr<ID3D11ComputeShader>> shaders_;  // null: not used yet
  std::array<ComPtr<ID3D11SamplerState>, SAMPLERS> samplers_;
  ComPtr<ID3D11Buffer> constants_;
  std::vector<uint8_t> constants_data_;
  std::vector<Texture> permanent_;
  std::vector<Texture> transient_;
  std::map<nrd::ResourceType, Texture> own_;
  std::array<uint32_t, 2> size_ = {};
  std::array<uint32_t, 2> last_rect_ = {};
  NrdRun run_;
  bool failed_ = false;  // the last Run began and did not end
  bool typed_reads_ = false;
};

}  // namespace twattila

#endif  // RENODX_NRD_D3D11
