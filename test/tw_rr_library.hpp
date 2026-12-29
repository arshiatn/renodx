/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's Ray Reconstruction library alone on D3D12, for tests of the library itself (tw_rr_forget, tw_rr_shine_factor): no add-on, no
// helper, no bridge. A test's own shader writes the inputs (u0 to u7: Plane; to u13 for Unsaid), then the library makes 3840 x 2160 of them.
// Creation and evaluation are the helper's, field for field (src/games/twattila/dlaa_helper/rr_d3d12.hpp Record: `create`, `parameters`),
// the formats the bridge's (src/games/twattila/dlaa_bridge.hpp Prepare). What differs: the frame time is 16.6667 ms in every frame, as in the
// maintainer's harness; one optional input more (Extra); each frame is waited for.
#pragma once

#include <windows.h>

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <iterator>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <psapi.h>

#include "../src/games/talesofarise_dlss/ngx_backend.hpp"
#include "../src/games/twattila/dlaa_helper/ngx_mode.hpp"
#include "../src/utils/float16.hpp"
#include "./tw_device.hpp"
#include "./tw_end_if_asked.hpp"

namespace tw_rr {

using Microsoft::WRL::ComPtr;

inline constexpr uint32_t OUTPUT_WIDTH = 3840;
inline constexpr uint32_t OUTPUT_HEIGHT = 2160;
inline constexpr float NEAR_PLANE = 0.1f;
inline constexpr float FAR_PLANE = 10000.f;
inline constexpr double VIEW_DEGREES = 60.;  // from the picture's lower edge to its upper one

// What the test's shader writes, u0 to u7; from REFLECTED_ALBEDO on only for a Feature with `unsaid`.
enum Plane : size_t {
  COLOR,
  DEPTH,
  MOTION,
  DIFFUSE_ALBEDO,
  SPECULAR_ALBEDO,
  NORMALS,
  ROUGHNESS,
  EXTRA,
  REFLECTED_ALBEDO,
  SHINY_RAY,  // its distance in the fourth number
  MATTE_RAY,  // the same
  MATTE_DISTANCE,
  BEFORE_FOG,
  BEFORE_PARTICLES,
  PLANE_COUNT,
};
// What the library takes the plane EXTRA for.
enum class Extra {
  NOT_TAKEN,
  DISOCCLUSION_MASK,
  RESPONSIVITY_MASK,
  HIT_DISTANCE,
};
// The inputs that only Streamline's header explains (sl_core_types.h:142-198), one a frame.
enum class Unsaid {
  NONE,
  REFLECTED_ALBEDO,
  SPECULAR_DIRECTION,
  SPECULAR_DIRECTION_DISTANCE,
  DIFFUSE_DIRECTION,
  DIFFUSE_DIRECTION_DISTANCE,
  DIFFUSE_DISTANCE,
  BEFORE_FOG,
  BEFORE_PARTICLES,
};
// What a Frame has more than most tests ask.
struct More {
  float yaw = 0.f;    // of the camera, radians to the right
  float pitch = 0.f;  // and up
  float right = 0.f;  // its place, metres
  Unsaid unsaid = Unsaid::NONE;
};

struct Feature {
  uint32_t preset = NVSDK_NGX_RayReconstruction_Hint_Render_Preset_F;
  uint32_t width = OUTPUT_WIDTH;
  uint32_t height = OUTPUT_HEIGHT;
  DXGI_FORMAT roughness = DXGI_FORMAT_R8_UNORM;
  bool unsaid = false;  // with the planes behind EXTRA
};
// A part of a picture; its width a multiple of 64, so that its rows lie close in the copy (D3D12_TEXTURE_DATA_PITCH_ALIGNMENT).
struct Box {
  uint32_t left = 0;
  uint32_t top = 0;
  uint32_t width = OUTPUT_WIDTH;
  uint32_t height = OUTPUT_HEIGHT;
  [[nodiscard]] size_t Pixels() const { return size_t{width} * height; }
};
using HalfTexel = std::array<uint16_t, 4>;

// Halton (2, 3) less a half: the pixels by which frame `frame`'s picture is moved, x right, y down (tw_motion_precision's Jitter).
inline std::array<float, 2> Jitter(uint32_t frame) {
  std::array<float, 2> jitter = {};
  for (size_t axis = 0; axis < 2; ++axis) {
    const uint32_t base = (axis == 0) ? 2 : 3;
    float fraction = 1.f;
    for (uint32_t index = frame + 1; index > 0; index /= base) {
      fraction /= static_cast<float>(base);
      jitter[axis] += fraction * static_cast<float>(index % base);
    }
    jitter[axis] -= 0.5f;
  }
  return jitter;
}

// The value of each half float, for the pictures read back.
inline const std::vector<float>& HalfValues() {
  static const std::vector<float> values = [] {
    std::vector<float> table(65536);
    for (uint32_t bits = 0; bits < table.size(); ++bits) table[bits] = renodx::utils::float16::Decode(static_cast<uint16_t>(bits));
    return table;
  }();
  return values;
}

// The clean light of a texture that slides 3 output pixels a frame to the right, at an output pixel's middle, `frame` frames on
// (tw_rr_wall.hlsli TextureA times OneRay's mean).
inline double CleanSlide(uint32_t x, uint32_t frame, size_t part) {
  constexpr std::array<double, 3> DARK = {0.10, 0.20, 0.08};
  constexpr std::array<double, 3> BRIGHT = {0.35, 0.45, 0.25};
  const double wave = 0.5 + (0.5 * std::sin((x + 0.5 - (3. * frame)) * 2. * std::numbers::pi / 12.));
  return (DARK[part] + ((BRIGHT[part] - DARK[part]) * wave)) * (1. - std::exp(-8.));
}

class Library {
 public:
  Library() = default;
  Library(const Library&) = delete;
  Library& operator=(const Library&) = delete;
  ~Library() {
    if (device_) {
      Wait();
      if (feature_ != nullptr) NVSDK_NGX_D3D12_ReleaseFeature(feature_);
      if (parameters_ != nullptr) NVSDK_NGX_D3D12_DestroyParameters(parameters_);
      if (started_) NVSDK_NGX_D3D12_Shutdown1(device_.Get());
    }
    if (event_ != nullptr) CloseHandle(event_);
  }

  // The device, the runtime of `folder`'s nvngx_dlssd.dll, and the pipeline of `kernel`. `layer`: with D3D12's debug layer.
  bool Start(const std::wstring& folder, std::span<const BYTE> kernel, bool layer) {
    if (ComPtr<ID3D12Debug> debug; layer && SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(debug.GetAddressOf())))) debug->EnableDebugLayer();
    const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
    constexpr D3D12_COMMAND_QUEUE_DESC QUEUE = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!adapter || event_ == nullptr || FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(device_.GetAddressOf())))
        || FAILED(device_->CreateCommandQueue(&QUEUE, IID_PPV_ARGS(queue_.GetAddressOf())))
        || FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence_.GetAddressOf())))
        || FAILED(device_->CreateCommandAllocator(QUEUE.Type, IID_PPV_ARGS(allocator_.GetAddressOf())))
        || FAILED(device_->CreateCommandList(0, QUEUE.Type, allocator_.Get(), nullptr, IID_PPV_ARGS(list_.GetAddressOf()))) || FAILED(list_->Close())) {
      return Fail("no D3D12 device");
    }
    if (layer && FAILED(device_.As(&messages_))) return Fail("no debug layer");
    constexpr D3D12_DESCRIPTOR_RANGE RANGE = {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = PLANE_COUNT};
    const std::array<D3D12_ROOT_PARAMETER, 2> roots = {{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.Num32BitValues = MOST_CONSTANTS}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &RANGE}},
    }};
    const D3D12_ROOT_SIGNATURE_DESC root = {.NumParameters = static_cast<UINT>(roots.size()), .pParameters = roots.data()};
    ComPtr<ID3DBlob> text;
    constexpr D3D12_DESCRIPTOR_HEAP_DESC HEAP = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = PLANE_COUNT, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, text.GetAddressOf(), nullptr))
        || FAILED(device_->CreateRootSignature(0, text->GetBufferPointer(), text->GetBufferSize(), IID_PPV_ARGS(root_.GetAddressOf())))
        || FAILED(device_->CreateDescriptorHeap(&HEAP, IID_PPV_ARGS(heap_.GetAddressOf())))) {
      return Fail("no root signature");
    }
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.pRootSignature = root_.Get(), .CS = {.pShaderBytecode = kernel.data(), .BytecodeLength = kernel.size()}};
    if (FAILED(device_->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(pipeline_.GetAddressOf())))) return Fail("the inputs' shader");
    if (!MakeTexture(DXGI_FORMAT_R16G16B16A16_FLOAT, OUTPUT_WIDTH, OUTPUT_HEIGHT, &output_)) return Fail("no output texture");
    const D3D12_HEAP_PROPERTIES readback = {.Type = D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC bytes = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                                       .Width = Box{}.Pixels() * sizeof(HalfTexel),
                                       .Height = 1,
                                       .DepthOrArraySize = 1,
                                       .MipLevels = 1,
                                       .SampleDesc = {.Count = 1},
                                       .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    void* mapped = nullptr;
    if (FAILED(device_->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &bytes, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(readback_.GetAddressOf())))
        || FAILED(readback_->Map(0, nullptr, &mapped))) {
      return Fail("no readback buffer");
    }
    read_ = static_cast<const std::byte*>(mapped);
    const wchar_t* paths[] = {folder.c_str()};
    const NVSDK_NGX_FeatureCommonInfo common = {.PathListInfo = {.Path = paths, .Length = 1}};
    int available = 0;
    started_ = NVSDK_NGX_SUCCEED(NVSDK_NGX_D3D12_Init_with_ProjectID(talesofarise::dlss::PROJECT_ID, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", L".", device_.Get(), &common));
    if (!started_ || NVSDK_NGX_FAILED(NVSDK_NGX_D3D12_GetCapabilityParameters(&parameters_))
        || NVSDK_NGX_FAILED(NVSDK_NGX_Parameter_GetI(parameters_, NVSDK_NGX_Parameter_SuperSamplingDenoising_Available, &available)) || available == 0) {
      return Fail("Ray Reconstruction did not start");
    }
    return true;
  }

  // A new feature, without any history, and its inputs' planes. The one before goes first.
  bool Make(const Feature& feature) {
    if (feature_ != nullptr) {
      NVSDK_NGX_D3D12_ReleaseFeature(feature_);
      feature_ = nullptr;
    }
    const std::array<DXGI_FORMAT, PLANE_COUNT> formats = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT,
                                                          DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, feature.roughness, DXGI_FORMAT_R16_FLOAT,
                                                          DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16_FLOAT,
                                                          DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT};
    planes_made_ = feature.unsaid ? PLANE_COUNT : REFLECTED_ALBEDO;
    for (size_t plane = 0; plane < planes_made_; ++plane) {
      if (planes_[plane]) {
        const D3D12_RESOURCE_DESC made = planes_[plane]->GetDesc();
        if (made.Width == feature.width && made.Height == feature.height && made.Format == formats[plane]) continue;
      }
      if (!MakeTexture(formats[plane], feature.width, feature.height, &planes_[plane])) return Fail("no input texture");
      D3D12_CPU_DESCRIPTOR_HANDLE at = heap_->GetCPUDescriptorHandleForHeapStart();
      at.ptr += plane * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
      device_->CreateUnorderedAccessView(planes_[plane].Get(), nullptr, nullptr, at);
    }
    for (const char* name : {NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_Quality,
                             NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_Balanced, NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_Performance,
                             NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_UltraPerformance, NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_UltraQuality}) {
      NVSDK_NGX_Parameter_SetUI(parameters_, name, feature.preset);
    }
    NVSDK_NGX_Parameter_SetI(parameters_, NVSDK_NGX_Parameter_FreeMemOnReleaseFeature, 1);
    const auto sizes = twattila::dlaa_helper::ReadRenderSizes(NGX_DLSSD_GET_OPTIMAL_SETTINGS, parameters_, OUTPUT_WIDTH, OUTPUT_HEIGHT);
    const auto choice = twattila::dlaa_helper::ChooseNgxMode(sizes, feature.width, feature.height, OUTPUT_WIDTH, OUTPUT_HEIGHT);
    if (!choice.known) return Fail("no mode of NVIDIA's for this size");
    NVSDK_NGX_DLSSD_Create_Params create = {
        .InDenoiseMode = NVSDK_NGX_DLSS_Denoise_Mode_DLUnified,
        .InRoughnessMode = NVSDK_NGX_DLSS_Roughness_Mode_Unpacked,
        .InUseHWDepth = NVSDK_NGX_DLSS_Depth_Type_HW,
        .InWidth = feature.width,
        .InHeight = feature.height,
        .InTargetWidth = OUTPUT_WIDTH,
        .InTargetHeight = OUTPUT_HEIGHT,
        .InPerfQualityValue = twattila::dlaa_helper::NGX_MODES[choice.mode],
        .InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes,
        .InEnableOutputSubrects = false,
    };
    if (!Open()) return false;
    const NVSDK_NGX_Result created = NGX_D3D12_CREATE_DLSSD_EXT(list_.Get(), 1, 1, &feature_, parameters_, &create);
    if (NVSDK_NGX_FAILED(created) || feature_ == nullptr) {
      list_->Close();
      return Fail(std::format("Ray Reconstruction was not created (0x{:08X})", static_cast<uint32_t>(created)));
    }
    width_ = feature.width;
    height_ = feature.height;
    first_ = true;
    return Execute();
  }

  // One frame: the test's shader with `constants` (b0), then the library; `boxes` of its output to read (Texel), one behind the other.
  // A new feature's first frame resets it, as the helper's.
  template <typename Constants>
  bool Frame(const Constants& constants, const std::array<float, 2>& jitter, Extra extra, bool reset, std::span<const Box> boxes, const More& more = {}) {
    static_assert(sizeof(Constants) % 4 == 0 && sizeof(Constants) / 4 <= MOST_CONSTANTS);
    if (!Open()) return false;
    ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
    list_->SetDescriptorHeaps(1, heaps);
    list_->SetComputeRootSignature(root_.Get());
    list_->SetComputeRoot32BitConstants(0, sizeof(Constants) / 4, &constants, 0);
    list_->SetComputeRootDescriptorTable(1, heap_->GetGPUDescriptorHandleForHeapStart());
    list_->SetPipelineState(pipeline_.Get());
    list_->Dispatch((width_ + 7) / 8, (height_ + 7) / 8, 1);
    MovePlanes(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    // Row vectors, y up, the camera at 0 looking along +z, but for `more` (NVIDIA takes both as writable pointers).
    const std::array<float, 2> cosines = {std::cos(more.yaw), std::cos(more.pitch)};
    const std::array<float, 2> sines = {std::sin(more.yaw), std::sin(more.pitch)};
    const std::array<float, 3> right = {cosines[0], 0.f, 0.f - sines[0]};
    const std::array<float, 3> above = {0.f - (sines[1] * sines[0]), cosines[1], 0.f - (sines[1] * cosines[0])};
    const std::array<float, 3> ahead = {cosines[1] * sines[0], sines[1], cosines[1] * cosines[0]};
    std::array<float, 16> world_to_view = {right[0], above[0], ahead[0], 0.f, right[1], above[1], ahead[1], 0.f, right[2], above[2], ahead[2], 0.f,
                                           0.f - (more.right * right[0]), 0.f - (more.right * above[0]), 0.f - (more.right * ahead[0]), 1.f};
    const auto up = static_cast<float>(1. / std::tan(VIEW_DEGREES * std::numbers::pi / 360.));
    constexpr float RANGE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    std::array<float, 16> view_to_clip = {up * OUTPUT_HEIGHT / OUTPUT_WIDTH, 0.f, 0.f, 0.f, 0.f, up, 0.f, 0.f, 0.f, 0.f, RANGE, 1.f, 0.f, 0.f, -NEAR_PLANE * RANGE, 0.f};
    const auto taken_as = [&](Extra what) { return (extra == what) ? planes_[EXTRA].Get() : nullptr; };
    const auto said = [&](Unsaid what, Plane plane) { return (more.unsaid == what) ? planes_[plane].Get() : nullptr; };
    NVSDK_NGX_D3D12_DLSSD_Eval_Params parameters = {
        .pInDiffuseAlbedo = planes_[DIFFUSE_ALBEDO].Get(),
        .pInSpecularAlbedo = planes_[SPECULAR_ALBEDO].Get(),
        .pInNormals = planes_[NORMALS].Get(),
        .pInRoughness = planes_[ROUGHNESS].Get(),
        .pInColor = planes_[COLOR].Get(),
        .pInOutput = output_.Get(),
        .pInDepth = planes_[DEPTH].Get(),
        .pInMotionVectors = planes_[MOTION].Get(),
        .InJitterOffsetX = jitter[0],
        .InJitterOffsetY = jitter[1],
        .InRenderSubrectDimensions = {.Width = width_, .Height = height_},
        .InReset = (reset || first_) ? 1 : 0,
        .InMVScaleX = 1.f,
        .InMVScaleY = 1.f,
        .pInReflectedAlbedo = said(Unsaid::REFLECTED_ALBEDO, REFLECTED_ALBEDO),
        .pInColorBeforeParticles = said(Unsaid::BEFORE_PARTICLES, BEFORE_PARTICLES),
        .pInColorBeforeFog = said(Unsaid::BEFORE_FOG, BEFORE_FOG),
        .pInDiffuseHitDistance = said(Unsaid::DIFFUSE_DISTANCE, MATTE_DISTANCE),
        .pInSpecularHitDistance = taken_as(Extra::HIT_DISTANCE),
        .pInDiffuseRayDirection = said(Unsaid::DIFFUSE_DIRECTION, MATTE_RAY),
        .pInSpecularRayDirection = said(Unsaid::SPECULAR_DIRECTION, SHINY_RAY),
        .pInDiffuseRayDirectionHitDistance = said(Unsaid::DIFFUSE_DIRECTION_DISTANCE, MATTE_RAY),
        .pInSpecularRayDirectionHitDistance = said(Unsaid::SPECULAR_DIRECTION_DISTANCE, SHINY_RAY),
        .pInWorldToViewMatrix = world_to_view.data(),
        .pInViewToClipMatrix = view_to_clip.data(),
        .InFrameTimeDeltaInMsec = 16.6667f,
        .pInDisocclusionMask = taken_as(Extra::DISOCCLUSION_MASK),
        .pInResponsivityMask = taken_as(Extra::RESPONSIVITY_MASK),
    };
    const NVSDK_NGX_Result evaluated = NGX_D3D12_EVALUATE_DLSSD_EXT(list_.Get(), feature_, parameters_, &parameters);
    first_ = false;
    MovePlanes(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (NVSDK_NGX_FAILED(evaluated)) {
      list_->Close();
      return Fail(std::format("Ray Reconstruction's evaluation failed (0x{:08X})", static_cast<uint32_t>(evaluated)));
    }
    if (!boxes.empty()) CopyOut(output_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, sizeof(HalfTexel), boxes);
    return Execute();
  }

  // What the last Frame read.
  [[nodiscard]] std::span<const HalfTexel> Texels(std::span<const Box> boxes) const {
    size_t texels = 0;
    for (const Box& box : boxes) texels += box.Pixels();
    return {reinterpret_cast<const HalfTexel*>(read_), texels};
  }

  // A plane as the library got it in the last Frame, its format's bits. A row of `box` fills a multiple of 256 bytes. Overwrites Texels.
  template <typename Texel>
  bool ReadPlane(Plane plane, const Box& box, std::vector<Texel>* texels) {
    if (!Open()) return false;
    CopyOut(planes_[plane].Get(), planes_[plane]->GetDesc().Format, sizeof(Texel), std::span(&box, 1));
    if (!Execute()) return false;
    const auto* first = reinterpret_cast<const Texel*>(read_);
    texels->assign(first, first + box.Pixels());
    return true;
  }

  // The debug layer's warnings and errors since the start, printed (up to 20).
  [[nodiscard]] size_t LayerMessages() const {
    if (!messages_) return 0;
    size_t bad = 0;
    for (UINT64 index = 0; index < messages_->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      messages_->GetMessage(index, nullptr, &bytes);
      std::vector<std::byte> memory(bytes);
      auto* message = reinterpret_cast<D3D12_MESSAGE*>(memory.data());
      if (FAILED(messages_->GetMessage(index, message, &bytes)) || message->Severity > D3D12_MESSAGE_SEVERITY_WARNING) continue;
      if (++bad <= 20) std::printf("  layer: %s\n", message->pDescription);
    }
    return bad;
  }

  // The file the runtime took: the one of the folder, or a newer one of the driver's own.
  static std::wstring LoadedFile() {
    std::array<HMODULE, 1024> modules = {};
    DWORD bytes = 0;
    EnumProcessModules(GetCurrentProcess(), modules.data(), sizeof(modules), &bytes);
    for (const HMODULE module : std::span(modules).first(std::min<size_t>(modules.size(), bytes / sizeof(HMODULE)))) {
      std::array<wchar_t, 1024> path = {};
      GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
      if (std::filesystem::path(path.data()).filename().wstring().find(L"dlssd") != std::wstring::npos) return path.data();
    }
    return L"";
  }

 private:
  static constexpr UINT MOST_CONSTANTS = 32;

  static bool Fail(const std::string& what) {
    std::printf("FAIL setup: %s\n", what.c_str());
    return false;
  }

  bool MakeTexture(DXGI_FORMAT format, uint32_t width, uint32_t height, ComPtr<ID3D12Resource>* texture) {
    constexpr D3D12_HEAP_PROPERTIES HEAP = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                      .Width = width,
                                      .Height = height,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .Format = format,
                                      .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    return SUCCEEDED(device_->CreateCommittedResource(&HEAP, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(texture->ReleaseAndGetAddressOf())));
  }

  // Before each request to the card; the one before it is done (Execute waits).
  bool Open() {
    tw_test::EndIfAsked();
    return (SUCCEEDED(allocator_->Reset()) && SUCCEEDED(list_->Reset(allocator_.Get(), nullptr))) || Fail("the command list");
  }

  bool Wait() {
    if (FAILED(queue_->Signal(fence_.Get(), ++value_)) || FAILED(fence_->SetEventOnCompletion(value_, event_))) return Fail("the fence");
    if (WaitForSingleObject(event_, 30'000) != WAIT_OBJECT_0) return Fail("the card did not answer for 30 s");
    return SUCCEEDED(device_->GetDeviceRemovedReason()) || Fail("the device is lost");
  }

  bool Execute() {
    if (FAILED(list_->Close())) return Fail("the command list's end");
    ID3D12CommandList* lists[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    return Wait();
  }

  static D3D12_RESOURCE_BARRIER Moved(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    return {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
            .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}};
  }
  void MovePlanes(D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    std::array<D3D12_RESOURCE_BARRIER, PLANE_COUNT> barriers = {};
    for (size_t plane = 0; plane < planes_made_; ++plane) barriers[plane] = Moved(planes_[plane].Get(), before, after);
    list_->ResourceBarrier(static_cast<UINT>(planes_made_), barriers.data());
  }

  void CopyOut(ID3D12Resource* texture, DXGI_FORMAT format, uint32_t texel_bytes, std::span<const Box> boxes) {
    const D3D12_RESOURCE_BARRIER to_source = Moved(texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list_->ResourceBarrier(1, &to_source);
    const D3D12_TEXTURE_COPY_LOCATION source = {.pResource = texture, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    UINT64 offset = 0;
    for (const Box& box : boxes) {
      const D3D12_TEXTURE_COPY_LOCATION target = {
          .pResource = readback_.Get(),
          .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
          .PlacedFootprint = {.Offset = offset, .Footprint = {.Format = format, .Width = box.width, .Height = box.height, .Depth = 1, .RowPitch = box.width * texel_bytes}},
      };
      const D3D12_BOX part = {.left = box.left, .top = box.top, .front = 0, .right = box.left + box.width, .bottom = box.top + box.height, .back = 1};
      list_->CopyTextureRegion(&target, 0, 0, 0, &source, &part);
      offset += box.Pixels() * texel_bytes;
    }
    const D3D12_RESOURCE_BARRIER back = Moved(texture, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list_->ResourceBarrier(1, &back);
  }

  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12InfoQueue> messages_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  ComPtr<ID3D12Fence> fence_;
  uint64_t value_ = 0;
  HANDLE event_ = nullptr;
  ComPtr<ID3D12RootSignature> root_;
  ComPtr<ID3D12PipelineState> pipeline_;
  ComPtr<ID3D12DescriptorHeap> heap_;
  std::array<ComPtr<ID3D12Resource>, PLANE_COUNT> planes_;
  size_t planes_made_ = 0;
  ComPtr<ID3D12Resource> output_;
  ComPtr<ID3D12Resource> readback_;
  const std::byte* read_ = nullptr;
  NVSDK_NGX_Parameter* parameters_ = nullptr;
  NVSDK_NGX_Handle* feature_ = nullptr;
  bool started_ = false;
  bool first_ = true;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
};

// Parts of pictures side by side, for the eye: x / (1 + x) and its root, eight bits. `rows` of `columns` pictures of one size.
inline bool SavePictures(const std::filesystem::path& path, size_t width, size_t height, size_t columns, std::span<const std::vector<std::array<float, 3>>> pictures) {
  const size_t rows = (pictures.size() + columns - 1) / columns;
  const size_t pitch = ((width * columns * 3) + 3) & ~size_t{3};
  std::vector<uint8_t> bytes(pitch * height * rows);
  for (size_t index = 0; index < pictures.size(); ++index) {
    for (size_t pixel = 0; pixel < width * height; ++pixel) {
      const size_t x = ((index % columns) * width) + (pixel % width);
      const size_t y = ((index / columns) * height) + (pixel / width);
      uint8_t* at = &bytes[(((height * rows) - 1 - y) * pitch) + (x * 3)];
      for (size_t part = 0; part < 3; ++part) {
        const float value = std::max(pictures[index][pixel][part], 0.f);
        at[2 - part] = static_cast<uint8_t>(std::lround(255.f * std::sqrt(value / (1.f + value))));
      }
    }
  }
  const BITMAPINFOHEADER info = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = static_cast<LONG>(width * columns), .biHeight = static_cast<LONG>(height * rows), .biPlanes = 1, .biBitCount = 24};
  const DWORD head = sizeof(BITMAPFILEHEADER) + sizeof(info);
  const BITMAPFILEHEADER file = {.bfType = 0x4D42, .bfSize = static_cast<DWORD>(head + bytes.size()), .bfOffBits = head};
  std::FILE* out = nullptr;
  if (_wfopen_s(&out, path.c_str(), L"wb") != 0) return false;
  const bool written = std::fwrite(&file, sizeof(file), 1, out) == 1 && std::fwrite(&info, sizeof(info), 1, out) == 1 && std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size();
  return std::fclose(out) == 0 && written;
}

}  // namespace tw_rr
