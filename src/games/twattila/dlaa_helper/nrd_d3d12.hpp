/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "rt_nrd_pair.h"

// NVIDIA's NRD (NVIDIA RTX SDKs License, github.com/NVIDIA-RTX/NRD: v4.18.1, 8f54396, its DXIL shaders in a static library;
// build.ps1 adds it when build\downloads\nrd holds it, built by its comment there; without it, the built-in denoisers).
#if __has_include(<NRD.h>)
#include <NRD.h>
#define RENODX_NRD 1
#endif

namespace twattila::dlaa_helper {

// The camera registers (clip = dot(position, row)) of a rigid view: row 3's xyz, clip.w's, of unit length within 0.01, so
// clip.w is the view's z. Nrd12::Run takes the registers apart only for such a view; RT AO at Half Resolution (NVIDIA)'s
// history needs one too (rt_d3d12.hpp, R-1994 4.5). Run's test as it was: a NaN length is not refused.
inline bool RigidView(const float* view_projection) {
  const float forward_length_squared = (view_projection[12] * view_projection[12]) + (view_projection[13] * view_projection[13])
                                       + (view_projection[14] * view_projection[14]);
  return !(std::abs(forward_length_squared - 1.f) > 0.010001825f);
}

// NRD-Sample's hit distance parameter A [NV: main a4f1be9 NRDSample.cpp:255, :3745]; its B 0.1 and C 20 are the library's.
static constexpr float NRD_HIT_DISTANCE_METRES = 3.f;

}  // namespace twattila::dlaa_helper

#if defined(RENODX_NRD)
namespace twattila::dlaa_helper {

// The frame time NRD-Sample counts its history by [NV: NRIFramework Timer.cpp Timer::UpdateFrameTime, main a47ff2ea, its
// "very smoothed" one; read by NRDSample.cpp:1771]: one a scene, every denoiser's.
class NrdFrameClock {
 public:
  // Once a request at `now_ms` (any steady clock); a game frame's later requests change nothing. [OURS: a time over
  // frames without a request (ray tracing off, a menu) is no frame's time; the sample draws every frame.]
  void Tick(uint32_t frame, double now_ms) {
    if (started_ && frame == last_frame_) return;
    if (started_ && frame == last_frame_ + 1) {
      const auto delta = static_cast<float>(now_ms - last_ms_);
      smoothed_ms_ += (delta - smoothed_ms_) / (1.f + ((1000.f / smoothed_ms_) * SMOOTHED_SECONDS));
    }
    started_ = true;
    last_frame_ = frame;
    last_ms_ = now_ms;
  }
  float SmoothedMs() const { return smoothed_ms_; }

 private:
  static constexpr float SMOOTHED_SECONDS = 0.2f;
  float smoothed_ms_ = 1.f;
  double last_ms_ = 0.0;
  uint32_t last_frame_ = 0;
  bool started_ = false;
};

// NRD-Sample's settings [NV: NRDSample.cpp, main a4f1be9, and for the occlusion, which main no longer has, sandbox 9262280;
// test/tw_nrd_settings holds each value]: its history in seconds of `fps`, never past the frames since the last reset
// (Nrd12::FramesSinceReset).
static constexpr float NRD_LIGHT_SECONDS = 0.33f;     // main :29, :1775
static constexpr float NRD_OCCLUSION_SECONDS = 0.5f;  // sandbox :29; also the library's default (NRDSettings.h:214)
static constexpr uint32_t NRD_MAX_FRAMES = 60;        // main :38
// The blur's lobe where the denoised SH is resolved at the pixel's own normal, which brings the detail back [NV: main
// :3751-3752; NRD README.md:938].
static constexpr float NRD_RESOLVED_LOBE_FACTOR = 1.333f;
// The antilag's luminance sigma where one pixel of four is traced (Quarter rates, the Light Bounce's coarser grids) [NV: NRD
// README.md:936 "recommended to increase sigmaScale in antilag settings", without a number; the sample traces no quarter
// rate]. [OURS: the number: NVIDIA's own larger one, NRDSettings.h's "old default was 4.0"; the library's is 2.]
static constexpr float NRD_QUARTER_SIGMA_SCALE = 4.f;
// Grass, leaves and cloth in the guide, as the sample's hair [NV: main :3488-3489, Shared.hlsli:62, :100]: thinner than a pixel,
// so their depth test takes disocclusionThresholdAlternate. Her hair's thickness in metres: every such pixel past half a metre.
static constexpr float NRD_STRAND_MATERIAL = 2.f;
static constexpr float NRD_STRAND_METRES = 80e-6f;

// REBLUR's for the Light Bounce and the reflections (main :547-556, :1771-1789). `units_per_metre`: the campaign's world unit
// is 25 m [NV: NRDSettings.h "if "unit" is not "meter", all default values must be converted"]; must equal the front's
// parameters (rt_scene.hlsli ReblurHitDistanceParameters). `quarter`: one pixel of four, or fewer, is traced. `seconds`: the
// history's length. `lobe_factor`: NRD_RESOLVED_LOBE_FACTOR for an SH signal that is resolved, else 1.
inline nrd::ReblurSettings NrdRadianceSettings(float fps, uint32_t frames_since_reset, float units_per_metre, bool quarter, float seconds, float lobe_factor) {
  const uint32_t frames = std::min({std::max(nrd::GetMaxAccumulatedFrameNum(seconds, fps), 1u), frames_since_reset, NRD_MAX_FRAMES});
  return {
      .hitDistanceParameters = {.A = NRD_HIT_DISTANCE_METRES * units_per_metre},
      .antilagSettings = {.luminanceSigmaScale = quarter ? NRD_QUARTER_SIGMA_SCALE : nrd::ReblurAntilagSettings{}.luminanceSigmaScale},
      .maxAccumulatedFrameNum = frames,
      .maxFastAccumulatedFrameNum = frames / 5,
      .maxStabilizedFrameNum = frames,
      .fastHistoryClampingSigmaScale = 1.5f,
      .lobeAngleFraction = nrd::ReblurSettings{}.lobeAngleFraction * lobe_factor,
      // The guide's ids are 0, NRD_STRAND_MATERIAL and 3, soldiers (aa_rr_guides.cs MaterialId). [OURS OP-260: 2, the least id
      // compared, an app's to choose with its table (NRDSettings.h:326-327; the sample's has metal: 0 and 1, main :550-551): the
      // ground and what grows on it share their history, a soldier's light never stays on the grass he leaves, whose depth test
      // is the wide one.]
      .minMaterialForDiffuse = NRD_STRAND_MATERIAL,
      .minMaterialForSpecular = NRD_STRAND_MATERIAL,
  };
}

// REBLUR's for the occlusion signals (AO, specular occlusion): "cleaner by the definition" (sandbox :616-624, :2206).
inline nrd::ReblurSettings NrdOcclusionSettings(float fps, uint32_t frames_since_reset, float units_per_metre, bool quarter) {
  nrd::ReblurSettings settings = NrdRadianceSettings(fps, frames_since_reset, units_per_metre, quarter, NRD_OCCLUSION_SECONDS, 1.f);
  settings.historyFixFrameNum = 2;
  settings.fastHistoryClampingSigmaScale = 1.1f;
  settings.minBlurRadius = 5.f;
  settings.lobeAngleFraction = 0.5f;
  return settings;
}

// REBLUR's for light a resampler gave (the torches' RTXDI, ReSTIR PT's paths), the pair's alone (R-2412): RTXDI FullSample's
// own [NV: fdbd9b3 UserInterface.h:237 (its 0.334 s), UserInterface.cpp:462-464, :1730-1743], the rest the library's. Not held
// back after a reset: that is NRD-Sample's, NRD restarts by itself.
inline nrd::ReblurSettings NrdResampledSettings(float fps, float units_per_metre) {
  const uint32_t history = std::min(static_cast<uint32_t>((0.334f * fps) + 0.5f), 40u);
  return {
      .hitDistanceParameters = {.A = NRD_HIT_DISTANCE_METRES * units_per_metre},
      .maxAccumulatedFrameNum = history,
      .maxFastAccumulatedFrameNum = std::max(history / 6, 2u),
      .maxStabilizedFrameNum = history,
      .hitDistanceReconstructionMode = nrd::HitDistanceReconstructionMode::AREA_3X3,
      .enableAntiFirefly = true,
  };
}

// SIGMA's (main :1783-1785, :3729-3731); its history is not held back after a reset. `toward_sun`: world space.
inline nrd::SigmaSettings NrdShadowSettings(float fps, const std::array<float, 3>& toward_sun) {
  return {
      .lightDirection = {toward_sun[0], toward_sun[1], toward_sun[2]},
      .maxStabilizedFrameNum = std::min(nrd::GetMaxAccumulatedFrameNum(nrd::SIGMA_DEFAULT_ACCUMULATION_TIME, fps), nrd::SIGMA_MAX_HISTORY_FRAME_NUM),
  };
}

}  // namespace twattila::dlaa_helper

// One NRD denoiser on the helper's D3D12 device, through NRD's own API (its compute dispatches on the caller's list, no
// NRI, nothing at run time beyond the helper): its pipelines, its pools, its inputs and output as textures of its own at
// the shared textures' size, one root signature (NRD's recommended shape: a root CBV, its samplers, a table of its most
// SRVs then its most UAVs). The camera is the bridge's view-projection (the game's registers), taken apart here: the addon
// has no separate matrices when it asks for a trace. Motion: the caller's screen-space motion when it has this frame's,
// else none but the camera's (NRD reprojects by these matrices).
namespace twattila::dlaa_helper {

class Nrd12 {
 public:
  template <typename T>
  using ComPtr = Microsoft::WRL::ComPtr<T>;

  ~Nrd12() {
    if (instance_ != nullptr) nrd::DestroyInstance(*instance_);
  }

  // The denoiser, its pools and pipelines at `width` x `height`, for `slots` requests at once; `finish_code`: a compute
  // shader of the caller's on this root signature (t and u registers from 0; FinishSh's constants b0, space1). `error`: why not.
  bool Create(ID3D12Device* device, nrd::Denoiser denoiser, UINT slots, uint32_t width, uint32_t height, const void* finish_code, size_t finish_bytes,
              std::string* error) {
    device_ = device;
    slots_ = slots;
    width_ = width;
    height_ = height;
    const nrd::DenoiserDesc denoiser_desc = {.identifier = IDENTIFIER, .denoiser = denoiser};
    const nrd::InstanceCreationDesc creation = {.denoisers = &denoiser_desc, .denoisersNum = 1};
    if (nrd::CreateInstance(creation, instance_) != nrd::Result::SUCCESS) {
      *error = "NRD: its instance failed";
      return false;
    }
    const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance_);
    srv_count_ = desc.descriptorPoolDesc.perSetTexturesMaxNum;
    uav_count_ = desc.descriptorPoolDesc.perSetStorageTexturesMaxNum;
    constants_size_ = (desc.constantBufferMaxDataSize + 255u) & ~255u;
    std::array<D3D12_DESCRIPTOR_RANGE, 2> ranges = {{
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = srv_count_, .BaseShaderRegister = desc.resourcesBaseRegisterIndex,
         .RegisterSpace = desc.resourcesSpaceIndex, .OffsetInDescriptorsFromTableStart = 0},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = uav_count_, .BaseShaderRegister = desc.resourcesBaseRegisterIndex,
         .RegisterSpace = desc.resourcesSpaceIndex, .OffsetInDescriptorsFromTableStart = srv_count_},
    }};
    const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV,
         .Descriptor = {.ShaderRegister = desc.constantBufferRegisterIndex, .RegisterSpace = desc.constantBufferAndSamplersSpaceIndex}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
         .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}},
    }};
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    for (uint32_t index = 0; index < desc.samplersNum; ++index) {
      const bool linear = desc.samplers[index] == nrd::Sampler::LINEAR_CLAMP;
      samplers.push_back({
          .Filter = linear ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT,
          .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
          .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
          .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
          .MaxLOD = D3D12_FLOAT32_MAX,
          .ShaderRegister = desc.samplersBaseRegisterIndex + index,
          .RegisterSpace = desc.constantBufferAndSamplersSpaceIndex,
      });
    }
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {
        .NumParameters = static_cast<UINT>(parameters.size()),
        .pParameters = parameters.data(),
        .NumStaticSamplers = static_cast<UINT>(samplers.size()),
        .pStaticSamplers = samplers.data(),
    };
    ComPtr<ID3DBlob> serialized;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, serialized.GetAddressOf(), nullptr))
        || FAILED(device_->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(root_.GetAddressOf())))) {
      *error = "NRD: its root signature failed";
      return false;
    }
    const auto pipeline = [&](const void* code, size_t bytes, ComPtr<ID3D12PipelineState>* state) {
      const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = root_.Get(), .CS = {.pShaderBytecode = code, .BytecodeLength = bytes}};
      return SUCCEEDED(device_->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(state->GetAddressOf())));
    };
    pipelines_.resize(desc.pipelinesNum);
    for (uint32_t index = 0; index < desc.pipelinesNum; ++index) {
      const nrd::ComputeShaderDesc& shader = desc.pipelines[index].computeShaderDXIL;
      if (shader.bytecode == nullptr || !pipeline(shader.bytecode, shader.size, &pipelines_[index])) {
        *error = "NRD: pipeline " + std::string(desc.pipelines[index].shaderIdentifier) + " failed";
        return false;
      }
    }
    if (!pipeline(finish_code, finish_bytes, &finish_)) {
      *error = "NRD: the finishing pass's pipeline failed";
      return false;
    }
    const auto pool = [&](const nrd::TextureDesc* textures, uint32_t count, std::vector<Texture>* made) {
      made->resize(count);
      for (uint32_t index = 0; index < count; ++index) {
        if (!Make(FORMATS[static_cast<size_t>(textures[index].format)], textures[index].downsampleFactor, &(*made)[index])) return false;
      }
      return true;
    };
    if (!pool(desc.permanentPool, desc.permanentPoolSize, &permanent_) || !pool(desc.transientPool, desc.transientPoolSize, &transient_)) {
      *error = "NRD: its textures failed (no memory)";
      return false;
    }
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = slots_ * MAX_TABLES * (srv_count_ + uav_count_),
                                                  .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    const D3D12_HEAP_PROPERTIES upload = {.Type = D3D12_HEAP_TYPE_UPLOAD};
    const D3D12_RESOURCE_DESC constants_desc = {
        .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
        .Width = uint64_t{slots_} * MAX_TABLES * constants_size_,
        .Height = 1,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
    };
    if (FAILED(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(heap_.GetAddressOf())))
        || FAILED(device_->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &constants_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                   IID_PPV_ARGS(constants_.GetAddressOf())))
        || FAILED(constants_->Map(0, nullptr, reinterpret_cast<void**>(&constants_data_)))) {
      *error = "NRD: its descriptors or constants failed";
      return false;
    }
    descriptor_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return true;
  }

  // An input or output of the denoiser's, a texture of this object's: the size over `downsample`. Null: no memory.
  ID3D12Resource* Add(nrd::ResourceType type, DXGI_FORMAT format, uint32_t downsample = 1) {
    Texture& texture = own_[type];
    return Make(format, downsample, &texture) ? texture.resource.Get() : nullptr;
  }

  // An `Add`ed one (null: none of that type).
  [[nodiscard]] ID3D12Resource* Added(nrd::ResourceType type) const {
    const auto found = own_.find(type);
    return (found != own_.end() ? found->second.resource.Get() : nullptr);
  }

  // This frame's dispatches on `list`, once a frame (they take its descriptor heap and root signature: the caller sets
  // its own again). `view_projection`: the camera's registers (clip = dot(position, row)) for places from `eye` (0: from the
  // map's origin); `drawn_jitter`: how far the picture
  // was drawn beside it, over the rect, x right, y down (0: not at all, or its rows hold it); `settings`: the denoiser's.
  // `Add`ed inputs hold this frame's data, in UAV or SRV state as this object last left them (all textures start as
  // UAVs). `screen_motion`: the caller's IN_MV in place of the `Add`ed one (RG16F, RG32F or RGBA32F with xy [NV: NRDDescs.h
  // IN_MV "RG16f+"], viewed in its own format; the rect's pixels to where each pixel
  // was last frame, without the jitter; in NON_PIXEL_SHADER_RESOURCE through Run); null: none but the camera's. NRD reads
  // its z too (float3, times motionVectorScale.z = 0 here): an RGBA32F one's z must stay finite (the add-on's typed store
  // fills it with a copy of x / y, which aa_dlaa_prepare keeps finite).
  // `restart`: this frame resets every denoiser's history (NRD-Sample's global reset, CLEAR_AND_RESTART [NV:
  // main :3481]). A new rect size continues it: NRD reprojects from rectSizePrev [NV: main :3472-3473, :3481].
  bool Run(ID3D12GraphicsCommandList* list, UINT slot, const std::array<float, 16>& view_projection, const std::array<float, 4>& eye,
           const std::array<float, 2>& drawn_jitter, uint32_t frame,
           bool restart, uint32_t width, uint32_t height, float units_per_metre, const void* settings, ID3D12Resource* screen_motion) {
    const auto row = [&](size_t index) { return std::array<float, 4>{view_projection[index * 4], view_projection[index * 4 + 1], view_projection[index * 4 + 2], view_projection[index * 4 + 3]}; };
    const auto dot3 = [](const std::array<float, 4>& a, const std::array<float, 4>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    // clip.w is the view's z (a rigid view, column vectors: the rows' xyz are the view's axes times the projection's
    // scales), what clip.x and y hold of it is the jitter's shear.
    if (!RigidView(view_projection.data())) return false;
    const std::array<float, 4> forward = row(3);
    const auto axis = [&](const std::array<float, 4>& line, float* scale, float* shear, float* to_view_translation, std::array<float, 3>* direction) {
      *shear = dot3(line, forward);
      const std::array<float, 4> along = {line[0] - *shear * forward[0], line[1] - *shear * forward[1], line[2] - *shear * forward[2], 0.f};
      *scale = std::sqrt(dot3(along, along));
      *direction = {along[0] / *scale, along[1] / *scale, along[2] / *scale};
      *to_view_translation = (line[3] - *shear * forward[3]) / *scale;
    };
    float x_scale = 0.f;
    float y_scale = 0.f;
    float x_shear = 0.f;
    float y_shear = 0.f;
    float x_translation = 0.f;
    float y_translation = 0.f;
    std::array<float, 3> right = {};
    std::array<float, 3> up = {};
    axis(row(0), &x_scale, &x_shear, &x_translation, &right);
    axis(row(1), &y_scale, &y_shear, &y_translation, &up);
    const std::array<float, 4> depth_row = row(2);
    const float depth_scale = dot3(depth_row, forward);
    nrd::CommonSettings common = {};
    const std::array<float, 16> world_to_view = {right[0],      up[0],         forward[0], 0.f,  //
                                                 right[1],      up[1],         forward[1], 0.f,  //
                                                 right[2],      up[2],         forward[2], 0.f,  //
                                                 x_translation, y_translation, forward[3], 1.f};
    const std::array<float, 16> view_to_clip = {x_scale, 0.f, 0.f, 0.f,  //
                                                0.f, y_scale, 0.f, 0.f,  //
                                                0.f, 0.f, depth_scale, 1.f,  //
                                                0.f, 0.f, depth_row[3] - depth_scale * forward[3], 0.f};
    const bool first = frame_index_ == 0;
    // Last frame's view for places from this frame's eye: x = R (p - last eye) + t is R (p - eye) + t + R (eye - last eye), in doubles
    // [NV: main :3457-3458, both views moved by the current camera's place].
    std::array<float, 16> world_to_view_before = first ? world_to_view : last_world_to_view_;
    for (size_t row = 0; !first && eye != last_eye_ && row < 3; ++row) {
      double along = world_to_view_before[12 + row];
      for (size_t axis = 0; axis < 3; ++axis) along += double{world_to_view_before[(axis * 4) + row]} * (double{eye[axis]} - double{last_eye_[axis]});
      world_to_view_before[12 + row] = static_cast<float>(along);
    }
    const uint32_t frames_since_reset = FramesSinceReset(frame, restart);
    std::memcpy(common.viewToClipMatrix, view_to_clip.data(), sizeof(common.viewToClipMatrix));
    std::memcpy(common.worldToViewMatrix, world_to_view.data(), sizeof(common.worldToViewMatrix));
    std::memcpy(common.viewToClipMatrixPrev, (first ? view_to_clip : last_view_to_clip_).data(), sizeof(common.viewToClipMatrixPrev));
    std::memcpy(common.worldToViewMatrixPrev, world_to_view_before.data(), sizeof(common.worldToViewMatrixPrev));
    // Where a pixel's sample lies from its middle [NV: NRDSettings.h:124 "sampleUv = pixelUv + cameraJitter"; NRDSample.cpp:
    // 3930-3933]: against the picture's own shift, which the rows hold as a shear (clip units, two across the rect, y up) or
    // the caller names. In pixels of the rect ([-0.5, 0.5]; NRD's SetCommonSettings refuses more).
    const std::array<float, 2> jitter = {std::clamp(-((x_shear * 0.5f) + drawn_jitter[0]) * static_cast<float>(width), -0.5f, 0.5f),
                                         std::clamp(((y_shear * 0.5f) - drawn_jitter[1]) * static_cast<float>(height), -0.5f, 0.5f)};
    // Motion [OFFICIAL: NRD README IN_MV "old = new + MV", non-jittered; NRDSettings.h motionVectorScale "pixelUvPrev =
    // pixelUv + mv.xy"; main :3459-3460]: the caller's pixels over the rect. Without it, zero world-space motion
    // [OFFICIAL: README "NRD can track camera motion internally"]: NRD reprojects by the matrices alone.
    // [OURS OP-257: z 0, 2D motion, where the sample's is 2.5D (main :3461): the add-ons' motion holds no view depth's
    // change yet; it comes with the motion lane (R-2381). NRD README.md:890: 2D motion "can lead to massive history reset on
    // moving objects".]
    const bool screen_space = screen_motion != nullptr;
#if defined(CONTROL_NRD_MOTION_UNSCALED)
    // CONTROL (tests only, R-1022's A/B): the pixels taken as uv.
    common.motionVectorScale[0] = screen_space ? 1.f : 0.f;
    common.motionVectorScale[1] = screen_space ? 1.f : 0.f;
#else
    common.motionVectorScale[0] = screen_space ? 1.f / static_cast<float>(std::max(width, 1u)) : 0.f;
    common.motionVectorScale[1] = screen_space ? 1.f / static_cast<float>(std::max(height, 1u)) : 0.f;
#endif
    common.motionVectorScale[2] = 0.f;
    common.isMotionVectorInWorldSpace = !screen_space;
    common.cameraJitter[0] = jitter[0];
    common.cameraJitter[1] = jitter[1];
    common.cameraJitterPrev[0] = first ? jitter[0] : last_jitter_[0];
    common.cameraJitterPrev[1] = first ? jitter[1] : last_jitter_[1];
    common.resourceSize[0] = static_cast<uint16_t>(width_);
    common.resourceSize[1] = static_cast<uint16_t>(height_);
    common.resourceSizePrev[0] = static_cast<uint16_t>(width_);
    common.resourceSizePrev[1] = static_cast<uint16_t>(height_);
    common.rectSize[0] = static_cast<uint16_t>(width);
    common.rectSize[1] = static_cast<uint16_t>(height);
    common.rectSizePrev[0] = static_cast<uint16_t>(first ? width : last_width_);
    common.rectSizePrev[1] = static_cast<uint16_t>(first ? height : last_height_);
    common.denoisingRange = denoising_range;
    common.disocclusionThresholdAlternate = 0.1f;  // main :3477
    common.strandMaterialID = NRD_STRAND_MATERIAL;
    common.strandThickness = NRD_STRAND_METRES * units_per_metre;
    // [OURS OP-258: isHistoryConfidenceAvailable stays off, where the sample has it with SHaRC (main :3483): its confidence is made of
    // SHaRC's gradient, which the helper does not have yet (R-2380).]
    common.frameIndex = frame_index_;
    common.accumulationMode = (frames_since_reset == 0) ? nrd::AccumulationMode::CLEAR_AND_RESTART : nrd::AccumulationMode::CONTINUE;
    common.timeDeltaBetweenFrames = fixed_frame_ms;
    if (nrd::SetCommonSettings(*instance_, common) != nrd::Result::SUCCESS || nrd::SetDenoiserSettings(*instance_, IDENTIFIER, settings) != nrd::Result::SUCCESS) return false;
    const nrd::DispatchDesc* dispatches = nullptr;
    uint32_t dispatch_count = 0;
    const nrd::Identifier identifier = IDENTIFIER;
#if defined(CONTROL_NRD_TWICE)
    const UINT first_table = second_call_ ? next_table_ : 0u;
#else
    const UINT first_table = 0u;
#endif
    if (nrd::GetComputeDispatches(*instance_, &identifier, 1, dispatches, dispatch_count) != nrd::Result::SUCCESS
        || first_table + dispatch_count + 1 > MAX_TABLES) {
      return false;
    }
    ++frame_index_;
    frames_since_reset_ = frames_since_reset;
    last_frame_ = frame;
    last_width_ = width;
    last_height_ = height;
    last_view_to_clip_ = view_to_clip;
    last_world_to_view_ = world_to_view;
    last_eye_ = eye;
    last_jitter_ = jitter;
    next_table_ = first_table;
    slot_ = slot;
    ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
    const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance_);
    D3D12_GPU_VIRTUAL_ADDRESS constants_address = constants_->GetGPUVirtualAddress();
    Texture screen_motion_texture = {.resource = screen_motion, .format = (screen_space ? screen_motion->GetDesc().Format : DXGI_FORMAT_UNKNOWN),
                                     .state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
    for (uint32_t index = 0; index < dispatch_count; ++index) {
      const nrd::DispatchDesc& dispatch = dispatches[index];
      const nrd::PipelineDesc& pipeline = desc.pipelines[dispatch.pipelineIndex];
      const UINT table = TableStart();
      std::vector<D3D12_RESOURCE_BARRIER> barriers;
      uint32_t resource = 0;
      UINT srv = 0;
      UINT uav = 0;
      for (uint32_t range = 0; range < pipeline.resourceRangesNum; ++range) {
        for (uint32_t count = 0; count < pipeline.resourceRanges[range].descriptorsNum; ++count) {
          const nrd::ResourceDesc& item = dispatch.resources[resource++];
          Texture& texture = (item.type == nrd::ResourceType::PERMANENT_POOL)          ? permanent_[item.indexInPool]
                             : (item.type == nrd::ResourceType::TRANSIENT_POOL)        ? transient_[item.indexInPool]
                             : (item.type == nrd::ResourceType::IN_MV && screen_space) ? screen_motion_texture
                                                                                       : own_[item.type];
          if (item.descriptorType == nrd::DescriptorType::TEXTURE) {
            Shown(&texture, table, srv++, &barriers);
          } else {
            Written(&texture, table, uav++, &barriers);
          }
        }
      }
      if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
      if (!dispatch.constantBufferDataMatchesPreviousDispatch && dispatch.constantBufferDataSize != 0) {
        // Each table's own constants (the slot's tables in order).
        const uint64_t offset = uint64_t{table / (srv_count_ + uav_count_)} * constants_size_;
        std::memcpy(constants_data_ + offset, dispatch.constantBufferData, dispatch.constantBufferDataSize);
        constants_address = constants_->GetGPUVirtualAddress() + offset;
      }
      list->SetComputeRootConstantBufferView(0, constants_address);
      list->SetComputeRootDescriptorTable(1, Gpu(table));
      list->SetPipelineState(pipelines_[dispatch.pipelineIndex].Get());
      list->Dispatch(dispatch.gridWidth, dispatch.gridHeight, 1);
    }
    // REBLUR's last pass binds the motion as an output: back to the state the caller hands it over in.
    if (screen_space && screen_motion_texture.state != D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) {
      const D3D12_RESOURCE_BARRIER back = Transitioned(&screen_motion_texture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
      list->ResourceBarrier(1, &back);
    }
#if defined(CONTROL_NRD_TWICE)
    // CONTROL (tests only, hn_proof.ps1): every request calls again for its frame, as a second request in one frame
    // would (its tables and constants after these, on the same list).
    if (!second_call_) {
      second_call_ = true;
      const bool again = Run(list, slot, view_projection, eye, drawn_jitter, frame, restart, width, height, settings, screen_motion);
      second_call_ = false;
      return again;
    }
#endif
    return true;
  }

  // The frames since this denoiser's history last began, 0 where Run for `frame` clears it [NV: main :946,
  // :1760-1767, :3481]: its first, a `restart`, and one that does not follow the last. Once a frame [OFFICIAL:
  // NRDSettings.h CommonSettings::frameIndex, "incremented by 1 on each frame, not on each SetCommonSettings call"]: NRD
  // steps a denoiser's history at every GetComputeDispatches (InstanceImpl.cpp UpdatePingPong), so a second call in one
  // frame (no host sends one today) clears it too [OURS: continuing would accumulate the frame twice].
  uint32_t FramesSinceReset(uint32_t frame, bool restart) const {
#if defined(CONTROL_NRD_SAME_FRAME_CONTINUES)
    // CONTROL (tests only, hn_proof.ps1): the rule before R-126, a second call in one frame continued.
    const bool follows = (frame == last_frame_ + 1 || frame == last_frame_);
#else
    const bool follows = (frame == last_frame_ + 1);
#endif
    return (frame_index_ != 0 && !restart && follows) ? frames_since_reset_ + 1 : 0u;
  }

  // What NRD-Sample caps its settings' frame rate at [NV: main :1771-1772], by `clock` or the fixed frame time.
  float Fps(const NrdFrameClock& clock) const {
    return std::min(1000.f / ((fixed_frame_ms > 0.f) ? fixed_frame_ms : clock.SmoothedMs()), 121.f);
  }

  // The caller's finishing pass after Run, on its root signature: t0 this object's `output`, t1 the caller's `shown` as
  // the format `shown_view` says (in a state it can be read in; null: this object's IN_VIEWZ), u0 the caller's `written`
  // (a UAV now), over the rect.
  void Finish(ID3D12GraphicsCommandList* list, nrd::ResourceType output, ID3D12Resource* shown, const D3D12_SHADER_RESOURCE_VIEW_DESC& shown_view, ID3D12Resource* written, DXGI_FORMAT written_format) {
    const UINT table = TableStart();
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    Shown(&own_[output], table, 0, &barriers);
    if (shown != nullptr) {
      device_->CreateShaderResourceView(shown, &shown_view, Cpu(table + 1));
    } else {
      Shown(&own_[nrd::ResourceType::IN_VIEWZ], table, 1, &barriers);
    }
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    const D3D12_UNORDERED_ACCESS_VIEW_DESC written_view = {.Format = written_format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(written, nullptr, &written_view, Cpu(table + srv_count_));
    list->SetComputeRootDescriptorTable(1, Gpu(table));
    list->SetPipelineState(finish_.Get());
    list->Dispatch((last_width_ + 7) / 8, (last_height_ + 7) / 8, 1);
    const D3D12_RESOURCE_BARRIER uav_barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &uav_barrier);
  }

  // The finishing pass of REBLUR_DIFFUSE_SH (rt_nrd_finish_sh.hlsl), at `width` x `height` render pixels, `scale` of them a
  // denoised texel each way: t0 / t2 this object's SH outputs, t1 `positions` (as `positions_view` says) and t3 `normals`,
  // both readable now, t4 this object's IN_VIEWZ, u0 `written` (R16G16B16A16_FLOAT, a UAV now). By the last Run's camera.
  void FinishSh(ID3D12GraphicsCommandList* list, ID3D12Resource* positions, const D3D12_SHADER_RESOURCE_VIEW_DESC& positions_view, ID3D12Resource* normals,
                ID3D12Resource* written, uint32_t width, uint32_t height, uint32_t scale) {
    const UINT table = TableStart();
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    Shown(&own_[nrd::ResourceType::OUT_DIFF_SH0], table, 0, &barriers);
    device_->CreateShaderResourceView(positions, &positions_view, Cpu(table + 1));
    Shown(&own_[nrd::ResourceType::OUT_DIFF_SH1], table, 2, &barriers);
    device_->CreateShaderResourceView(normals, nullptr, Cpu(table + 3));
    Shown(&own_[nrd::ResourceType::IN_VIEWZ], table, 4, &barriers);
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    const D3D12_UNORDERED_ACCESS_VIEW_DESC written_view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(written, nullptr, &written_view, Cpu(table + srv_count_));
    struct {  // rt_nrd_finish_sh.hlsl Resolve
      std::array<float, 4> depth_row;
      std::array<float, 3> camera;
      uint32_t scale;
      std::array<uint32_t, 2> grid;
      std::array<uint32_t, 2> pixels;
    } resolve = {.scale = scale, .grid = {last_width_, last_height_}, .pixels = {width, height}};
    // World to view is a rotation and a translation (Run): the camera is the translation taken back through the rotation.
    const std::array<float, 16>& view = last_world_to_view_;
    resolve.depth_row = {view[2], view[6], view[10], view[14]};
    for (size_t axis = 0; axis < resolve.camera.size(); ++axis) {
      resolve.camera[axis] = -((view[axis * 4] * view[12]) + (view[(axis * 4) + 1] * view[13]) + (view[(axis * 4) + 2] * view[14]));
    }
    const uint64_t offset = uint64_t{table / (srv_count_ + uav_count_)} * constants_size_;
    std::memcpy(constants_data_ + offset, &resolve, sizeof(resolve));
    list->SetComputeRootConstantBufferView(0, constants_->GetGPUVirtualAddress() + offset);
    list->SetComputeRootDescriptorTable(1, Gpu(table));
    list->SetPipelineState(finish_.Get());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    const D3D12_RESOURCE_BARRIER uav_barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &uav_barrier);
  }

  // The finishing pass of the pair (rt_nrd_finish.hlsl NRD_FINISH_PAIR; REBLUR_DIFFUSE_SPECULAR), width x height: t0 / t1 this
  // object's two outputs (`denoised` off, or a Run that refused: its packed inputs), t2 its IN_VIEWZ, t3 `light_surface`
  // (RGBA32_UINT) and t4 `positions` (as `positions_view` says), both readable now; u0 `bounce` (R16G16B16A16_FLOAT) and u1
  // `light` (as `light_format`), UAVs now; null for what `flags` leave out. `ran`: this frame's Run on `list` returned true; if
  // not, this pass sets the heap, the root signature and `slot`'s first table, which Run sets only when it goes through. `flags`:
  // rt_nrd_pair.h PAIR_*. `strength`: read with PAIR_PATHS alone, above 0 then (at 0 no light gets through the bounce: the
  // caller leaves PAIR_PATHS out and the torches come finished in `light`).
  void FinishPair(ID3D12GraphicsCommandList* list, UINT slot, bool ran, bool denoised, ID3D12Resource* light_surface, ID3D12Resource* positions,
                  const D3D12_SHADER_RESOURCE_VIEW_DESC& positions_view, ID3D12Resource* bounce, ID3D12Resource* light, DXGI_FORMAT light_format,
                  uint32_t width, uint32_t height, float strength, uint32_t flags) {
    assert(srv_count_ >= 5 && uav_count_ >= 2 && ((flags & PAIR_PATHS) == 0 || strength > 0.f));
    if (!ran) {
      slot_ = slot;
      next_table_ = 0;
      ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
      list->SetDescriptorHeaps(1, heaps);
      list->SetComputeRootSignature(root_.Get());
    }
    const UINT table = TableStart();
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    Shown(&own_[(ran && denoised) ? nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST : nrd::ResourceType::IN_DIFF_RADIANCE_HITDIST], table, 0, &barriers);
    Shown(&own_[(ran && denoised) ? nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST : nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST], table, 1, &barriers);
    Shown(&own_[nrd::ResourceType::IN_VIEWZ], table, 2, &barriers);
    const D3D12_SHADER_RESOURCE_VIEW_DESC surface_view = {.Format = DXGI_FORMAT_R32G32B32A32_UINT,
                                                          .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                          .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                          .Texture2D = {.MipLevels = 1}};
    device_->CreateShaderResourceView(light_surface, &surface_view, Cpu(table + 3));
    device_->CreateShaderResourceView(positions, &positions_view, Cpu(table + 4));
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    const D3D12_UNORDERED_ACCESS_VIEW_DESC bounce_view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(bounce, nullptr, &bounce_view, Cpu(table + srv_count_));
    const D3D12_UNORDERED_ACCESS_VIEW_DESC light_view = {.Format = light_format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(light, nullptr, &light_view, Cpu(table + srv_count_ + 1));
    const struct {  // rt_nrd_finish.hlsl Pair
      std::array<uint32_t, 2> size;
      float one_over_strength;
      uint32_t flags;
    } pair = {.size = {width, height}, .one_over_strength = (strength > 0.f) ? 1.f / strength : 0.f, .flags = flags};
    const uint64_t offset = uint64_t{table / (srv_count_ + uav_count_)} * constants_size_;
    std::memcpy(constants_data_ + offset, &pair, sizeof(pair));
    list->SetComputeRootConstantBufferView(0, constants_->GetGPUVirtualAddress() + offset);
    list->SetComputeRootDescriptorTable(1, Gpu(table));
    list->SetPipelineState(finish_.Get());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    const D3D12_RESOURCE_BARRIER uav_barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &uav_barrier);
  }

  // The inputs (and output: its contents stay) back to UAVs for the caller's passes before the next Run.
  void ToWritten(ID3D12GraphicsCommandList* list) {
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    for (auto& [type, texture] : own_) {
      if (texture.state != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) barriers.push_back(Transitioned(&texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
    }
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
  }

  // This denoiser's textures' memory (pools and own), for the status.
  uint64_t Bytes() const {
    uint64_t bytes = 0;
    const auto add = [&](const Texture& texture) {
      if (!texture.resource) return;
      const D3D12_RESOURCE_DESC desc = texture.resource->GetDesc();
      bytes += device_->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
    };
    for (const Texture& texture : permanent_) add(texture);
    for (const Texture& texture : transient_) add(texture);
    for (const auto& [type, texture] : own_) add(texture);
    return bytes;
  }

  // NRD's frame time in ms; 0 = NRD's own clock, which no other run repeats. REBLUR reads it, SIGMA and the occlusion
  // denoiser do not. Set by RENODX_TW_TEST_LOCKSTEP, the recorder, and R-1931's lab switch in the lab and hash builds
  // (rt_d3d12.hpp EnsureNrd, RENODX_TW_NRD_FIXED_FRAME_TIME).
  static constexpr float STEADY_FRAME_MS = 16.66f;
  float fixed_frame_ms = 0.f;
  // World units: the view depth from which a pixel is no surface (the sky's, rt_nrd_front.hlsl SKY_VIEW_Z, is past it).
  // [OURS OP-259: no caller sets it: past every surface, where the sample's is 4 x its scene's radius (main :391-393, :3475).
  // NRD's shaders ask it only whether a pixel is a surface; the screen shows surfaces that no ray tracing scene here holds,
  // and by that scene's radius those would count as sky.]
  float denoising_range = 1.0000831e6f;

#if __has_include("rt_recorder_build.h")
  // The recorder's (rt_d3d12.hpp): the history (the permanent pool's textures, resting in their states), the last frame's
  // fields; a play-back's denoiser takes them again with NRD's first use spent (a first use clears the history).
  static constexpr uint32_t LIBRARY = 0x8f54396;  // the NRD whose history it is, its commit
  struct Kept {
    uint32_t frame_index = 0;
    uint32_t last_frame = 0;
    uint32_t last_width = 0;
    uint32_t last_height = 0;
    std::array<float, 16> last_view_to_clip = {};
    std::array<float, 16> last_world_to_view = {};
    std::array<float, 2> last_jitter = {};
    std::array<float, 4> last_eye = {};
    uint32_t library = LIBRARY;
  };
  std::vector<std::pair<ID3D12Resource*, D3D12_RESOURCE_STATES>> History() const {
    std::vector<std::pair<ID3D12Resource*, D3D12_RESOURCE_STATES>> history;
    for (const Texture& texture : permanent_) history.emplace_back(texture.resource.Get(), texture.state);
    return history;
  }
  Kept Saved() const {
    return {.frame_index = frame_index_, .last_frame = last_frame_, .last_width = last_width_, .last_height = last_height_,
            .last_view_to_clip = last_view_to_clip_, .last_world_to_view = last_world_to_view_, .last_jitter = last_jitter_, .last_eye = last_eye_};
  }
  void Restore(const Kept& kept) {
    frame_index_ = kept.frame_index;
    // At most this many frames since its last reset: its frames after the first (a recording's fields hold no more; they
    // stay as they are so that the older recordings still fit).
    frames_since_reset_ = std::max(kept.frame_index, 1u) - 1;
    last_frame_ = kept.last_frame;
    last_width_ = kept.last_width;
    last_height_ = kept.last_height;
    last_view_to_clip_ = kept.last_view_to_clip;
    last_world_to_view_ = kept.last_world_to_view;
    last_jitter_ = kept.last_jitter;
    last_eye_ = kept.last_eye;
    nrd::CommonSettings common = {};
    common.resourceSize[0] = common.resourceSizePrev[0] = common.rectSize[0] = common.rectSizePrev[0] = static_cast<uint16_t>(width_);
    common.resourceSize[1] = common.resourceSizePrev[1] = common.rectSize[1] = common.rectSizePrev[1] = static_cast<uint16_t>(height_);
    common.isMotionVectorInWorldSpace = true;
    common.denoisingRange = denoising_range;
    common.timeDeltaBetweenFrames = fixed_frame_ms;
    common.frameIndex = frame_index_ - 1;
    nrd::SetCommonSettings(*instance_, common);
  }
#endif

 private:
  struct Texture {
    ComPtr<ID3D12Resource> resource;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  };
  static constexpr nrd::Identifier IDENTIFIER = 1;
  // At most this many dispatches a request (with its clearing frame and the finishing pass).
  static constexpr UINT MAX_TABLES = 96;
  // nrd::Format's order.
  static constexpr std::array<DXGI_FORMAT, static_cast<size_t>(nrd::Format::MAX_NUM)> FORMATS = {
      DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_SNORM, DXGI_FORMAT_R8_UINT, DXGI_FORMAT_R8_SINT,
      DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8G8_SNORM, DXGI_FORMAT_R8G8_UINT, DXGI_FORMAT_R8G8_SINT,
      DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_SNORM, DXGI_FORMAT_R8G8B8A8_UINT, DXGI_FORMAT_R8G8B8A8_SINT, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
      DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16_SNORM, DXGI_FORMAT_R16_UINT, DXGI_FORMAT_R16_SINT, DXGI_FORMAT_R16_FLOAT,
      DXGI_FORMAT_R16G16_UNORM, DXGI_FORMAT_R16G16_SNORM, DXGI_FORMAT_R16G16_UINT, DXGI_FORMAT_R16G16_SINT, DXGI_FORMAT_R16G16_FLOAT,
      DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R16G16B16A16_SNORM, DXGI_FORMAT_R16G16B16A16_UINT, DXGI_FORMAT_R16G16B16A16_SINT, DXGI_FORMAT_R16G16B16A16_FLOAT,
      DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32_SINT, DXGI_FORMAT_R32_FLOAT,
      DXGI_FORMAT_R32G32_UINT, DXGI_FORMAT_R32G32_SINT, DXGI_FORMAT_R32G32_FLOAT,
      DXGI_FORMAT_R32G32B32_UINT, DXGI_FORMAT_R32G32B32_SINT, DXGI_FORMAT_R32G32B32_FLOAT,
      DXGI_FORMAT_R32G32B32A32_UINT, DXGI_FORMAT_R32G32B32A32_SINT, DXGI_FORMAT_R32G32B32A32_FLOAT,
      DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UINT, DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R9G9B9E5_SHAREDEXP,
  };

  bool Make(DXGI_FORMAT format, uint32_t downsample, Texture* texture) const {
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = std::max((width_ + downsample - 1) / downsample, 1u),
        .Height = std::max((height_ + downsample - 1) / downsample, 1u),
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = format,
        .SampleDesc = {.Count = 1},
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
    };
    texture->format = format;
    return SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                                                      IID_PPV_ARGS(texture->resource.GetAddressOf())));
  }
  static D3D12_RESOURCE_BARRIER Transitioned(Texture* texture, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                            .Transition = {.pResource = texture->resource.Get(),
                                                           .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                           .StateBefore = texture->state,
                                                           .StateAfter = after}};
    texture->state = after;
    return barrier;
  }
  UINT TableStart() { return ((slot_ * MAX_TABLES) + next_table_++) * (srv_count_ + uav_count_); }
  D3D12_CPU_DESCRIPTOR_HANDLE Cpu(UINT index) const { return {heap_->GetCPUDescriptorHandleForHeapStart().ptr + (SIZE_T{index} * descriptor_size_)}; }
  D3D12_GPU_DESCRIPTOR_HANDLE Gpu(UINT index) const { return {heap_->GetGPUDescriptorHandleForHeapStart().ptr + (uint64_t{index} * descriptor_size_)}; }
  void Shown(Texture* texture, UINT table, UINT place, std::vector<D3D12_RESOURCE_BARRIER>* barriers) const {
    if (texture->state != D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) barriers->push_back(Transitioned(texture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE));
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = texture->format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    device_->CreateShaderResourceView(texture->resource.Get(), &view, Cpu(table + place));
  }
  void Written(Texture* texture, UINT table, UINT place, std::vector<D3D12_RESOURCE_BARRIER>* barriers) const {
    if (texture->state == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
      barriers->push_back({.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = texture->resource.Get()}});
    } else {
      barriers->push_back(Transitioned(texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
    }
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = texture->format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(texture->resource.Get(), nullptr, &view, Cpu(table + srv_count_ + place));
  }

  ID3D12Device* device_ = nullptr;
  nrd::Instance* instance_ = nullptr;
  ComPtr<ID3D12RootSignature> root_;
  std::vector<ComPtr<ID3D12PipelineState>> pipelines_;
  ComPtr<ID3D12PipelineState> finish_;
  ComPtr<ID3D12DescriptorHeap> heap_;
  ComPtr<ID3D12Resource> constants_;
  uint8_t* constants_data_ = nullptr;
  std::vector<Texture> permanent_;
  std::vector<Texture> transient_;
  std::map<nrd::ResourceType, Texture> own_;
  UINT slots_ = 0;
  UINT slot_ = 0;
  UINT next_table_ = 0;
  UINT srv_count_ = 0;
  UINT uav_count_ = 0;
  UINT descriptor_size_ = 0;
  uint32_t constants_size_ = 0;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  uint32_t frame_index_ = 0;
  uint32_t frames_since_reset_ = 0;
  uint32_t last_frame_ = 0;
  uint32_t last_width_ = 0;
  uint32_t last_height_ = 0;
  std::array<float, 16> last_view_to_clip_ = {};
  std::array<float, 16> last_world_to_view_ = {};
  std::array<float, 2> last_jitter_ = {};
  std::array<float, 4> last_eye_ = {};  // the eye last_world_to_view_'s places are from
#if defined(CONTROL_NRD_TWICE)
  bool second_call_ = false;
#endif
};

}  // namespace twattila::dlaa_helper
#endif  // RENODX_NRD
