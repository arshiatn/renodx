/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

#include <nvsdk_ngx.h>
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_dlssd_d3d.h>

#include "../../talesofarise_dlss/ngx_backend.hpp"
#include "../../../utils/format.hpp"
#include "./gpu_completion.hpp"
#include "./motion_xy.hpp"
#include "./ngx_mode.hpp"
#include "./rr_guides.hpp"
#if __has_include("rt_recorder_build.h")
#include "./rr_pictures.hpp"  // tests only
#endif

// The DLAA helper's Ray Reconstruction (NVIDIA's denoising DLAA / DLSS) through D3D12: D3D11's crashes in NVIDIA's D3D11
// driver when the GPU is waited for right after it (as the bridge's fence makes the game wait), so this runs on a D3D12
// queue of its own, which waits for the addon's fence value and signals the next. The addon's shared textures and
// fence are opened in D3D12 as well (states: COMMON between the APIs). Tales' DLSS add-on goes through this helper too
// (its own D3D12 copy in the game's process was deleted 2026-11-22: talesofarise_dlss/ngx_backend.hpp).
namespace twattila::dlaa_helper {

using Microsoft::WRL::ComPtr;

// The textures as the bridge orders them, opened in D3D12.
enum Input : size_t {
  COLOR,
  DEPTH,
  MOTION,
  OUTPUT,
  DIFFUSE_ALBEDO,
  SPECULAR_ALBEDO,
  NORMALS,
  ROUGHNESS,
  INPUT_COUNT,
};
// What FSR and XeSS read of them (upscale_d3d12.hpp).
constexpr size_t UPSCALE_INPUTS = OUTPUT + 1;
// Ray Reconstruction's optional inputs, in the bridge's order (RR_EXTRA_*).
enum ExtraInput : size_t { PARTICLE_LAYER, COLOR_BEFORE, DOF_GUIDE, EXTRA_INPUTS };

// Requests in flight: each with its own command allocator and list.
constexpr size_t SLOTS = 3;

// A D3D12 device on the game's GPU of its own, apart from D3D12CreateDevice's one of the process (ray tracing's without
// the Agility SDK). While anything holds a device a GPU reset removed no new device can be made in this process
// (D3D12CreateDevice and the factories answer with the removal), and Streamline does not let go of the device it was
// given (ATN 2026-11-03: Ray Reconstruction's hang took Streamline's device with it, off by then: no Ray
// Reconstruction, FSR or XeSS until the game ended). RENODX_TW_D3D12_DEBUG (tests; D3D12's debug layer): its messages
// in a debugger's output.
inline HRESULT MakeOwnDevice(IDXGIAdapter1* adapter, ComPtr<ID3D12Device>* device) {
  constexpr GUID DEVICE_FACTORY = {0x114863bf, 0xc386, 0x4aee, {0xb3, 0x9d, 0x8f, 0x0b, 0xbb, 0x06, 0x29, 0x55}};  // CLSID_D3D12DeviceFactory
  constexpr GUID DEBUG_LAYER = {0xf2352aeb, 0xdd84, 0x49fe, {0xb9, 0x7b, 0xa9, 0xdc, 0xfd, 0xcc, 0x1b, 0x4f}};      // CLSID_D3D12Debug
  if (ComPtr<ID3D12DeviceFactory> factory; SUCCEEDED(D3D12GetInterface(DEVICE_FACTORY, IID_PPV_ARGS(factory.GetAddressOf())))) {
    factory->SetFlags(D3D12_DEVICE_FACTORY_FLAG_DISALLOW_STORING_NEW_DEVICE_AS_SINGLETON);
    if (ComPtr<ID3D12Debug> debug; GetEnvironmentVariableW(L"RENODX_TW_D3D12_DEBUG", nullptr, 0) != 0
                                   && SUCCEEDED(factory->GetConfigurationInterface(DEBUG_LAYER, IID_PPV_ARGS(debug.GetAddressOf())))) {
      debug->EnableDebugLayer();
    }
    if (SUCCEEDED(factory->CreateDevice(adapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(device->GetAddressOf())))) return S_OK;
  }
  return D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(device->GetAddressOf()));
}

// One request's settings.
struct Request {
  uint64_t value = 0;  // the addon's fence value its inputs are written at (the next is signalled after)
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t output_width = 0;
  uint32_t output_height = 0;
  float jitter_x = 0.f;
  float jitter_y = 0.f;
  bool reset = false;
  uint32_t preset = 0;  // NVSDK_NGX_RayReconstruction_Hint_Render_Preset
  std::array<float, 16> world_to_view = {};
  std::array<float, 16> view_to_clip = {};
  // The addon's specular hit distance written this frame (Attila's v17: by its ray-traced reflections).
  bool hit_distance = false;
  uint32_t extra_inputs = 0;  // bits of ExtraInput: written for this evaluation
  // FSR's: its RCAS pass's sharpness (0-1; 0: no pass) and the game's view-space unit in metres.
  float sharpness = 0.f;
  float metres_per_unit = 1.f;
  bool exposure = false;  // XeSS's: the addon's exposure texture holds this frame's
  bool fsr_masks = false;  // FSR's: the addon's two masks hold this frame's
  // Ray Reconstruction's: what the mirrors show (null: no ray tracing), and the frame whose paths the picture shows (RrPsr::NO_FRAME: none).
  const PsrShare* mirrors = nullptr;
  uint32_t paths_frame = RrPsr::NO_FRAME;
  // Ray Reconstruction's: what lies over its two colour guides behind them (dlaa_bridge.h RR_LAST_*), and that pass's camera.
  uint32_t last_guides = 0;
  std::array<float, dlaa_bridge::RR_LAST_CAMERA> last_camera = {};
};

class RayReconstruction12 {
 public:
  // A D3D12 device on the game's GPU and NVIDIA's D3D12 runtime from `folder` (nvngx_dlssd.dll); false: unavailable.
  bool Initialize(IDXGIAdapter1* adapter, const std::wstring& folder) {
    if (failed_) return false;
    if (device_) return true;
    // Not for good: tried again while it is asked for (MakeOwnDevice).
    ComPtr<ID3D12Device> device;
    if (const HRESULT made = MakeOwnDevice(adapter, &device); FAILED(made)) {
      status_ = std::format("Ray Reconstruction: no D3D12 device on the game's GPU (0x{:08X})", static_cast<uint32_t>(made));
      return false;
    }
    return Initialize(device.Get(), folder);
  }

  // As above on `device` (Tales: its add-on's own, beside the game's D3D11 one).
  bool Initialize(ID3D12Device* device, const std::wstring& folder) {
    if (failed_) return false;
    if (device_) return true;
    device_ = device;
    const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    if (FAILED(device_->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(queue_.GetAddressOf())))
        || FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(own_fence_.GetAddressOf())))) {
      return Fail("Ray Reconstruction: no D3D12 queue");
    }
    for (Slot& slot : slots_) {
      if (FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(slot.allocator.GetAddressOf())))
          || FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.allocator.Get(), nullptr,
                                               IID_PPV_ARGS(slot.list.GetAddressOf())))
          || FAILED(slot.list->Close())) {
        return Fail("Ray Reconstruction: no D3D12 command lists");
      }
    }
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (event_ == nullptr) return Fail("Ray Reconstruction: no completion event");
    std::wstring cache(MAX_PATH, L'\0');
    cache.resize(GetTempPathW(MAX_PATH, cache.data()));
    cache += L"RenoDX_TW_DLAA";
    CreateDirectoryW(cache.c_str(), nullptr);
    const wchar_t* paths[] = {folder.c_str()};
    const NVSDK_NGX_FeatureCommonInfo common_info = {.PathListInfo = {.Path = paths, .Length = 1}};
    int available = 0;
    if (const NVSDK_NGX_Result started = NVSDK_NGX_D3D12_Init_with_ProjectID(talesofarise::dlss::PROJECT_ID, NVSDK_NGX_ENGINE_TYPE_CUSTOM,
                                                                             talesofarise::dlss::ENGINE_VERSION, cache.c_str(), device_.Get(), &common_info);
        NVSDK_NGX_FAILED(started)) {
      return Fail(std::format("Ray Reconstruction: NVIDIA's D3D12 runtime did not start (0x{:08X})", static_cast<uint32_t>(started)));
    }
    initialized_ = true;
    NVSDK_NGX_Result asked = NVSDK_NGX_D3D12_GetCapabilityParameters(&parameters_);
    if (NVSDK_NGX_SUCCEED(asked) && parameters_ != nullptr) {
      asked = NVSDK_NGX_Parameter_GetI(parameters_, NVSDK_NGX_Parameter_SuperSamplingDenoising_Available, &available);
    }
    // A driver too old [NV: DLSS Programming Guide 310.6.0 5.2.6; DLSS-RR Integration Guide, chapter 2: 580.00 or newer].
    if (int needs_driver = 0; parameters_ != nullptr
                              && NVSDK_NGX_SUCCEED(NVSDK_NGX_Parameter_GetI(parameters_, NVSDK_NGX_Parameter_SuperSamplingDenoising_NeedsUpdatedDriver, &needs_driver))
                              && needs_driver != 0) {
      unsigned int major = 0;
      unsigned int minor = 0;
      if (NVSDK_NGX_SUCCEED(NVSDK_NGX_Parameter_GetUI(parameters_, NVSDK_NGX_Parameter_SuperSamplingDenoising_MinDriverVersionMajor, &major))
          && NVSDK_NGX_SUCCEED(NVSDK_NGX_Parameter_GetUI(parameters_, NVSDK_NGX_Parameter_SuperSamplingDenoising_MinDriverVersionMinor, &minor))) {
        return Fail(std::format("Ray Reconstruction needs NVIDIA driver {}.{:02} or newer", major, minor));
      }
      return Fail("Ray Reconstruction needs a newer NVIDIA driver");
    }
    if (NVSDK_NGX_FAILED(asked) || parameters_ == nullptr || available == 0) {
      return Fail(std::format("Ray Reconstruction unavailable (0x{:08X}, available {}; nvngx_dlssd.dll next to nvngx_dlss.dll?)",
                              static_cast<uint32_t>(asked), available));
    }
    status_ = "Ray Reconstruction ready";
    return true;
  }

  // The addon's textures (bridge order; handles still open), fence, specular hit distance (0: none) and rt_sun, the fog's numbers in it
  // (0: none); false: not all could be opened (the last two may stay closed).
  bool Open(const std::array<uint64_t, INPUT_COUNT>& textures, uint64_t fence, uint64_t hit_distance = 0,
            const std::array<uint64_t, EXTRA_INPUTS>& extra = {}, uint64_t sun = 0) {
    Close();
    if (!device_) return false;
    const auto not_opened = [&] {
      Close();
      status_ = "Ray Reconstruction: the shared textures could not be opened";
      return false;
    };
    for (size_t index = 0; index < INPUT_COUNT; ++index) {
      if (FAILED(device_->OpenSharedHandle(reinterpret_cast<HANDLE>(textures[index]), IID_PPV_ARGS(inputs_[index].GetAddressOf())))) {
        return not_opened();
      }
    }
    motion_xy_.Open(device_.Get(), inputs_[MOTION].Get());
    if (FAILED(device_->OpenSharedHandle(reinterpret_cast<HANDLE>(fence), IID_PPV_ARGS(fence_.GetAddressOf())))) return not_opened();
    if (hit_distance != 0) device_->OpenSharedHandle(reinterpret_cast<HANDLE>(hit_distance), IID_PPV_ARGS(hit_distance_.GetAddressOf()));
    for (size_t index = 0; index < EXTRA_INPUTS; ++index) {
      if (extra[index] != 0) device_->OpenSharedHandle(reinterpret_cast<HANDLE>(extra[index]), IID_PPV_ARGS(extra_[index].GetAddressOf()));
    }
    if (sun != 0 && FAILED(device_->OpenSharedHandle(reinterpret_cast<HANDLE>(sun), IID_PPV_ARGS(sun_.GetAddressOf())))) {
      reshade::log::message(reshade::log::level::warning, "[TW DLAA helper] Ray Reconstruction could not open the fog's numbers: no fog behind what the mirrors show.");
    }
    AskAgain();
    return true;
  }

  // Its commands done, the textures let go (the game's GPU can be frames behind: releasing them under a request still
  // waiting for its value removed the device, 2026-11-03).
  void Close() {
    WaitForGpuBeforeRelease(own_fence_.Get(), event_, own_value_, GPU_WAIT_TIMEOUT, "Ray Reconstruction");
    motion_xy_.Close();
    guides_.mirrors.Close();
    inputs_ = {};
    hit_distance_.Reset();
    sun_.Reset();
    extra_ = {};
    fence_.Reset();
  }

  // One request: the queue waits for the addon's fence value, Ray Reconstruction runs, the next value is signalled
  // (also when it could not run, so the game never waits for nothing). False: it did not run.
  bool Evaluate(const Request& request) {
    if (!fence_ || !queue_) return false;
    static const long test_removal_at = TestCallAt(L"RENODX_TW_TEST_DEVICE_REMOVAL");
    static long test_evaluations = 0;
    if (++test_evaluations == test_removal_at) {
      if (ComPtr<ID3D12Device5> device5; SUCCEEDED(device_.As(&device5))) device5->RemoveDevice();
    }
    Slot& slot = slots_[next_slot_];
    next_slot_ = (next_slot_ + 1) % SLOTS;
    evaluated_ = false;
    const bool recorded = !failed_ && Record(request, &slot);
    queue_->Wait(fence_.Get(), request.value);
    if (recorded) {
      ID3D12CommandList* lists[] = {slot.list.Get()};
      queue_->ExecuteCommandLists(1, lists);
    }
    queue_->Signal(fence_.Get(), request.value + 1);
    queue_->Signal(own_fence_.Get(), ++own_value_);
    slot.value = own_value_;
#if __has_include("rt_recorder_build.h")
    if (recorded) {
      pictures_.Submitted(own_fence_.Get(), own_value_);
    }
#endif
    return evaluated_;
  }

  // Its feature freed (Super Resolution runs instead); the next request makes it again.
  void ReleaseFeature() {
    if (feature_ == nullptr) return;
    WaitForGpuBeforeRelease(own_fence_.Get(), event_, own_value_, GPU_WAIT_TIMEOUT, "Ray Reconstruction");
    NVSDK_NGX_D3D12_ReleaseFeature(feature_);
    feature_ = nullptr;
    motion_xy_.Release();
  }

  // What a feature is created for: the render size, the output size, the preset.
  using Key = std::array<uint32_t, 5>;
  // NVIDIA refused this key on this set, or D3D12 stopped: not asked again before AskAgain (other sizes and presets are), Super
  // Resolution runs instead (main.cpp).
  [[nodiscard]] bool Refuses(const Key& key) const { return failed_ || refused_.contains(key); }
  // What was refused may be asked for again (main.cpp: behind a pause, when the memory it wanted can be free).
  void AskAgain() {
    refused_.clear();
    tried_.reset();
  }
  // Ray Reconstruction's own render sizes at an output size [NV: DLSS-RR Integration Guide 3.2 p. 13]; all zero where it
  // did not start.
  [[nodiscard]] NgxRenderSizes RenderSizes(uint32_t output_width, uint32_t output_height) const {
    if (parameters_ == nullptr) return {};
    return ReadRenderSizes(NGX_DLSSD_GET_OPTIMAL_SETTINGS, parameters_, output_width, output_height);
  }
  [[nodiscard]] bool Ready() const { return fence_ != nullptr; }
  // Initialize has nothing left to try: its device made (it can be lost since: Lost), or refused for good (main.cpp: the
  // side-by-side making then skips it, its render sizes are an answer).
  [[nodiscard]] bool Settled() const { return device_ != nullptr || failed_; }
  // NVIDIA's runtime runs here and this card and driver have the feature.
  [[nodiscard]] bool Started() const { return initialized_ && !failed_; }
  // It can not run on this device at all (Refuses: this size and preset alone).
  [[nodiscard]] bool Failed() const { return failed_; }
  // A GPU reset removed its device (the helper makes a new one).
  [[nodiscard]] HRESULT RemovedReason() const { return device_ ? device_->GetDeviceRemovedReason() : S_OK; }
  [[nodiscard]] bool Lost() const { return FAILED(RemovedReason()); }
  [[nodiscard]] const std::string& Status() const { return status_; }
  // The same for this key: why it was refused, also when another size ran since (not where D3D12 stopped behind it).
  [[nodiscard]] const std::string& Status(const Key& key) const {
    const auto refusal = refused_.find(key);
    return (!failed_ && refusal != refused_.end()) ? refusal->second : status_;
  }

  // NVIDIA's runtime lets go of this device (its feature and parameters first). The D3D12 objects stay for the destructor,
  // which may then run on another thread: NGX's API is not thread safe, its calls stay on the requests' thread (main.cpp).
  void Shutdown() {
    WaitForGpuBeforeRelease(own_fence_.Get(), event_, own_value_, GPU_WAIT_TIMEOUT, "Ray Reconstruction");
#if __has_include("rt_recorder_build.h")
    pictures_.Finish();
#endif
    ReleaseFeature();
    if (parameters_ != nullptr) {
      NVSDK_NGX_D3D12_DestroyParameters(parameters_);
      parameters_ = nullptr;
    }
    if (initialized_) {
      NVSDK_NGX_D3D12_Shutdown1(device_.Get());
      initialized_ = false;
    }
  }

  ~RayReconstruction12() {
    Shutdown();
    if (event_ != nullptr) CloseHandle(event_);
  }

 private:
  static_assert(SLOTS == RrPsr::HEAP_SLOTS);
  struct Slot {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    uint64_t value = 0;  // own_fence_'s value after its last use
  };

  bool Fail(std::string status) {
    failed_ = true;
    status_ = std::move(status);
    return false;
  }

  // Said once: Refuses holds its requests back from here on.
  void Refuse(const Key& key, std::string status) {
    refused_[key] = status;
    status_ = std::move(status);
    reshade::log::message(reshade::log::level::warning,
                          std::format("[TW DLAA helper] {}: DLSS runs instead until its sizes or preset change, or a pause of over 10 s.", status_).c_str());
  }

  // The request's commands into the slot's list (the feature made again when its size, mode or preset changes); false:
  // nothing recorded.
  bool Record(const Request& request, Slot* slot) {
    // Its last use not proven done on a live device: its allocator still feeds the GPU, nothing is recorded.
    // This request only (the next asks again, its history new: the game's GPU can be seconds behind, the device is live).
    const auto unfinished = [&] {
      status_ = "Ray Reconstruction: its GPU work did not finish";
      first_frame_ = true;
      return false;
    };
    if (!WaitForGpu(own_fence_.Get(), event_, slot->value, GPU_WAIT_TIMEOUT)) return unfinished();
    ID3D12GraphicsCommandList* list = slot->list.Get();
    HRESULT list_reset = slot->allocator->Reset();
    if (SUCCEEDED(list_reset)) list_reset = list->Reset(slot->allocator.Get(), nullptr);
    if (FAILED(list_reset)) return Fail(std::format("Ray Reconstruction: D3D12 stopped (its list's reset 0x{:08X})", static_cast<uint32_t>(list_reset)));
#if defined(RENODX_TW_TEST_DLSS_TIMING)
    UINT64 test_frequency = 0;
    void* test_mapped = nullptr;
    if (const UINT width = std::exchange(test_timed_width_, 0u);
        width != 0 && SUCCEEDED(queue_->GetTimestampFrequency(&test_frequency)) && SUCCEEDED(test_ticks_->Map(0, nullptr, &test_mapped))) {
      const auto* ticks = static_cast<const uint64_t*>(test_mapped);
      const double ms = 1000.0 * static_cast<double>(ticks[1] - ticks[0]) / static_cast<double>(test_frequency);
      test_ticks_->Unmap(0, nullptr);
      reshade::log::message(reshade::log::level::info,
                            std::format("[TW DLAA helper] timing: Ray Reconstruction with its motion, input width {}: GPU {:.4f} ms", width, ms).c_str());
    }
#endif
    const Key key = {request.width, request.height, request.output_width, request.output_height, request.preset};
    std::string created;  // the creation's line (logged with the motion NVIDIA gets, below)
    if (feature_ == nullptr || created_ != key) {
      if (feature_ != nullptr) {
        // Gone before the new one is made [NV: Donut src/render/DLSS-DX12.cpp:112-119, :144-148].
        if (!WaitForGpu(own_fence_.Get(), event_, own_value_, GPU_WAIT_TIMEOUT)) {
          list->Close();
          return unfinished();
        }
        NVSDK_NGX_D3D12_ReleaseFeature(feature_);
        feature_ = nullptr;
      }
      const NgxRenderSizes sizes = RenderSizes(request.output_width, request.output_height);
      const NgxModeChoice choice = ChooseNgxMode(sizes, request.width, request.height, request.output_width, request.output_height);
      // DLAA needs no answer of NVIDIA's: its size is the output's.
      if (!choice.known && (request.width != request.output_width || request.height != request.output_height)) {
        list->Close();
        // No feature, so no copy either (the GPU was waited for above, before the feature before went).
        motion_xy_.Release();
        Refuse(key, std::format("Ray Reconstruction gave no render sizes for an output of {} x {}", request.output_width, request.output_height));
        return false;
      }
      for (const char* preset_name : {NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_DLAA,
                                      NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_Quality,
                                      NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_Balanced,
                                      NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_Performance,
                                      NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_UltraPerformance,
                                      NVSDK_NGX_Parameter_RayReconstruction_Hint_Render_Preset_UltraQuality}) {
        NVSDK_NGX_Parameter_SetUI(parameters_, preset_name, request.preset);
      }
      // ReleaseFeature then really frees (else NGX caches its memory until Shutdown).
      NVSDK_NGX_Parameter_SetI(parameters_, NVSDK_NGX_Parameter_FreeMemOnReleaseFeature, 1);
      // At the request's size: a named mode's optimal one when the addon sends that [NV: DLSS Programming Guide 3.2.2
      // p. 12, "passed exactly as given"].
      // [OURS] Any other size (Ultra Quality's 77 % where NGX has none, the Custom scales) is created at itself too, not at the closest
      // mode's optimal size: Ray Reconstruction has no dynamic resolution (DLSS-RR Integration Guide 3.3 p. 13), so a
      // feature takes one input size only, and the player's pick is kept (R-2352; no size was refused in run H1).
      // No AutoExposure, and the evaluation's exposure fields stay at their defaults [NV: ibid. 3.7 p. 23, "not
      // supported"].
      NVSDK_NGX_DLSSD_Create_Params create = {
          .InDenoiseMode = NVSDK_NGX_DLSS_Denoise_Mode_DLUnified,
          .InRoughnessMode = NVSDK_NGX_DLSS_Roughness_Mode_Unpacked,
          .InUseHWDepth = NVSDK_NGX_DLSS_Depth_Type_HW,
          .InWidth = request.width,
          .InHeight = request.height,
          .InTargetWidth = request.output_width,
          .InTargetHeight = request.output_height,
          .InPerfQualityValue = NGX_MODES[choice.mode],
          .InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes,
          .InEnableOutputSubrects = false,
      };
      const std::string described =
          DescribeNgxMode(sizes, choice, request.preset, request.width, request.height, request.output_width, request.output_height);
      static const long test_fails_at = TestCallAt(L"RENODX_TW_TEST_RR_CREATE_FAILS");
      // Each creation at this input width refused, for good (0: none, -1: at any).
      static const long test_fails_width = TestCallAt(L"RENODX_TW_TEST_RR_CREATE_FAILS_WIDTH");
      static long test_creations = 0;
      const bool test_fails = ++test_creations == test_fails_at || test_fails_width < 0
                              || (test_fails_width != 0 && request.width == static_cast<uint32_t>(test_fails_width));
      const NVSDK_NGX_Result create_result =
          (test_fails ? NVSDK_NGX_Result_FAIL_OutOfGPUMemory : NGX_D3D12_CREATE_DLSSD_EXT(list, 1, 1, &feature_, parameters_, &create));
      if (NVSDK_NGX_FAILED(create_result) || feature_ == nullptr) {
        list->Close();
        if (feature_ != nullptr) {
          NVSDK_NGX_D3D12_ReleaseFeature(std::exchange(feature_, nullptr));
        }
        motion_xy_.Release();
        const std::string refusal = std::format("Ray Reconstruction could not be created ({}0x{:08X}; {})",
                                                (create_result == NVSDK_NGX_Result_FAIL_OutOfGPUMemory ? "not enough video memory, " : ""),
                                                static_cast<uint32_t>(create_result), described);
        // The next evaluation makes it again, whether one stood before or not [NV: Streamline 2.14.16 source/plugins/sl.dlss_d/
        // dlss_dEntry.cpp:362: without a feature each evaluation does]; refused then too, DLSS runs instead as for any size NVIDIA does not
        // take [NV: RTX Remix a437ee8 rtx_ray_reconstruction.cpp:148-152, rtx_dlss.cpp:200-215: a refused one ends in another upscaler; its
        // step over Ultra Performance is left out: the player's mode stays]. As DLSS's own (ngx_backend.hpp).
        if (std::exchange(tried_, key) != key) {
          status_ = refusal;
          reshade::log::message(reshade::log::level::warning, std::format("[TW DLAA helper] {}: tried again at the next frame.", refusal).c_str());
        } else {
          Refuse(key, refusal);
        }
        return false;
      }
      created_ = key;
      // Not at another size's success: after the tone mapper a frame at 100 % comes between two refused ones (anti_aliasing.hpp Update).
      if (tried_ == key) {
        tried_.reset();
      }
      first_frame_ = true;
      created = described;
    }
    // D-17 F0 (R-684, tests only, no row): RENODX_TW_TEST_RR_NO_HIT_DISTANCE passes no specular hit distance (RR
    // without a reflection input on any build); RENODX_TW_TEST_RR_SPECULAR_MV passes the colour-before input (RGBA16F)
    // as the specular motion vectors instead, and no hit distance and no colour before: one form per evaluation
    // [OFFICIAL: RRG 3.4.9 p17, the hit distance "only needed if Specular Motion Vectors are not provided"; RTXPT
    // Sample.cpp:3768].
    static const bool test_no_hit_distance =
        GetEnvironmentVariableW(L"RENODX_TW_TEST_RR_NO_HIT_DISTANCE", nullptr, 0) != 0;
    static const bool test_specular_mv = GetEnvironmentVariableW(L"RENODX_TW_TEST_RR_SPECULAR_MV", nullptr, 0) != 0;
    // The inputs, then the specular hit distance and the optional inputs when written this frame. The colour before
    // transparency and the depth-of-field guide only for the presets that read them [NV: RRG 3.4.11 p. 18, 3.4.13 p. 19:
    // E and F; Default lets NVIDIA choose].
    ID3D12Resource* hit_distance =
        (request.hit_distance && !test_no_hit_distance && !test_specular_mv) ? hit_distance_.Get() : nullptr;
    const bool reads_guides = request.preset == NVSDK_NGX_RayReconstruction_Hint_Render_Preset_Default
                              || request.preset == NVSDK_NGX_RayReconstruction_Hint_Render_Preset_E
                              || request.preset == NVSDK_NGX_RayReconstruction_Hint_Render_Preset_F;
    std::array<ID3D12Resource*, EXTRA_INPUTS> extra = {};
    for (size_t index = 0; index < EXTRA_INPUTS; ++index) {
      if ((request.extra_inputs & (1u << index)) != 0u && (reads_guides || index == PARTICLE_LAYER)) extra[index] = extra_[index].Get();
    }
    constexpr size_t MAX_BARRIERS = size_t{INPUT_COUNT} + 1 + EXTRA_INPUTS;
    std::array<D3D12_RESOURCE_BARRIER, MAX_BARRIERS> barriers;
    UINT barrier_count = 0;
#if defined(RENODX_TW_TEST_DLSS_TIMING)
    if (!test_times_) {
      const D3D12_QUERY_HEAP_DESC times = {.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP, .Count = 2};
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_READBACK};
      const D3D12_RESOURCE_DESC ticks = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = 2 * sizeof(uint64_t), .Height = 1,
                                         .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1},
                                         .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
      if (SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &ticks, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                     IID_PPV_ARGS(test_ticks_.ReleaseAndGetAddressOf())))) {
        device_->CreateQueryHeap(&times, IID_PPV_ARGS(test_times_.GetAddressOf()));
      }
    }
    if (test_times_) {
      list->EndQuery(test_times_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
      test_timed_width_ = request.width;
    }
#endif
    // The motion NVIDIA reads: its copy's render rect recorded first (motion_xy.hpp).
    ID3D12Resource* motion = (internal::MotionDirect() ? inputs_[MOTION].Get() : motion_xy_.Record(list, request.width, request.height));
    // Then the mirrors' pixels of the guides and of that motion, and the fog over the guides.
    if (guides_.mirrors.Stale(request.mirrors)) {
      WaitForGpuBeforeRelease(own_fence_.Get(), event_, own_value_, GPU_WAIT_TIMEOUT, "Ray Reconstruction");
      guides_.mirrors.Open(device_.Get(), request.mirrors);
    }
    motion = guides_.Record(device_.Get(), list, static_cast<size_t>(slot - slots_.data()), request.paths_frame, request.width, request.height,
                            {.motion = motion,
                             .shared_motion = inputs_[MOTION].Get(),
                             .normals = inputs_[NORMALS].Get(),
                             .roughness = inputs_[ROUGHNESS].Get(),
                             .diffuse_albedo = inputs_[DIFFUSE_ALBEDO].Get(),
                             .specular_albedo = inputs_[SPECULAR_ALBEDO].Get()},
                            {.parts = request.last_guides, .camera = request.last_camera, .depth = inputs_[DEPTH].Get(), .sun = sun_.Get()});
    if (!created.empty()) {
      // R-2396: the Motion Vector Precision test reads the formats.
      std::ostringstream inputs;
      inputs << "motion " << motion->GetDesc().Format << ", depth " << inputs_[DEPTH]->GetDesc().Format;
      reshade::log::message(reshade::log::level::info,
                            std::format("[TW DLAA helper] Ray Reconstruction created: {}; inputs: {}.", created, inputs.str()).c_str());
      reshade::log::message(reshade::log::level::info,
                            ("[TW DLAA helper] Loaded module nvngx_dlssd.dll: " + talesofarise::dlss::LoadedModels(L"nvngx_dlssd.dll", L"dlssd")).c_str());
    }
    for (size_t index = 0; index < MAX_BARRIERS; ++index) {
      ID3D12Resource* resource = hit_distance;
      if (index < INPUT_COUNT) {
        resource = ((index == MOTION) ? motion : inputs_[index].Get());
      } else if (index > INPUT_COUNT) {
        resource = extra[index - INPUT_COUNT - 1];
      }
      if (resource == nullptr) continue;
      barriers[barrier_count++] = {
          .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
          .Transition = {
              .pResource = resource,
              .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
              .StateBefore = D3D12_RESOURCE_STATE_COMMON,
              .StateAfter = (index == OUTPUT ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
          },
      };
    }
    list->ResourceBarrier(barrier_count, barriers.data());
    // The time since the last frame [NV: DLSS Programming Guide 9.4 item 8, optional: "helps in determining the amount to
    // denoise or anti-alias"; RTX Remix rtx_context.cpp:2029 sends it, Streamline's sl.dlss_d has no field for it].
    // Ray Reconstruction 310.9.16 does not read it: the same picture at 0 to 100 ms (preset F, which Default is, 12-22; a
    // newer DLL: compare 0 against 100 again). A feature's first evaluation has no earlier one: Remix's default, 16 ms
    // (rtx_ray_reconstruction.h:53), and so has one kept between battles (over 1 s); at every other reset the real time, as Remix.
    // RENODX_TW_TEST_RR_FRAME_MS (tests; the harness sets 16.6667): this value every frame, so that equal runs stay equal.
    static const std::optional<float> test_frame_ms = [] {
      std::array<char, 32> value = {};
      const DWORD length = GetEnvironmentVariableA("RENODX_TW_TEST_RR_FRAME_MS", value.data(), static_cast<DWORD>(value.size()));
      return (length != 0 && length < value.size()) ? std::optional(std::strtof(value.data(), nullptr)) : std::nullopt;
    }();
    const bool reset = request.reset || first_frame_;
    const auto now = std::chrono::steady_clock::now();
    const float frame_ms =
        (first_frame_ || now - last_time_ > std::chrono::seconds(1)) ? 16.f : std::chrono::duration<float, std::milli>(now - last_time_).count();
    last_time_ = now;
    // NVIDIA takes the matrices as writable pointers.
    auto world_to_view = request.world_to_view;
    auto view_to_clip = request.view_to_clip;
    // pInColor: the add-on's frame (anti_aliasing.hpp Apply): the lit scene before the tone mapper, linear [NV: RRG 3.1 p. 12,
    // before tone mapping]; Attila's DLSS Input after it: t00's light, still before PsychoV35, linear or ~the root of t00^2.2.
    NVSDK_NGX_D3D12_DLSSD_Eval_Params parameters = {
        .pInDiffuseAlbedo = inputs_[DIFFUSE_ALBEDO].Get(),
        .pInSpecularAlbedo = inputs_[SPECULAR_ALBEDO].Get(),
        .pInNormals = inputs_[NORMALS].Get(),
        .pInRoughness = inputs_[ROUGHNESS].Get(),
        .pInColor = inputs_[COLOR].Get(),
        .pInOutput = inputs_[OUTPUT].Get(),
        .pInDepth = inputs_[DEPTH].Get(),
        .pInMotionVectors = motion,
        .InJitterOffsetX = request.jitter_x,
        .InJitterOffsetY = request.jitter_y,
        .InRenderSubrectDimensions = {.Width = request.width, .Height = request.height},
        .InReset = reset ? 1 : 0,
        .InMVScaleX = 1.f,
        .InMVScaleY = 1.f,
        .pInColorBeforeTransparency = test_specular_mv ? nullptr : extra[COLOR_BEFORE],
        .pInDepthOfFieldGuide = extra[DOF_GUIDE],
        .pInSpecularHitDistance = hit_distance,
        .pInWorldToViewMatrix = world_to_view.data(),
        .pInViewToClipMatrix = view_to_clip.data(),
        .InFrameTimeDeltaInMsec = test_frame_ms.value_or(frame_ms),
        .pInMotionVectorsReflections = test_specular_mv ? extra[COLOR_BEFORE] : nullptr,
        .pInTransparencyLayer = extra[PARTICLE_LAYER],
    };
#if __has_include("rt_recorder_build.h")
#if defined(CONTROL_RR_PICTURES_BEFORE)
    const NVSDK_NGX_D3D12_DLSSD_Eval_Params pictured = parameters;  // the pictures of what it was meant to get: test/tw_rr_psr must fail
#else
    const NVSDK_NGX_D3D12_DLSSD_Eval_Params& pictured = parameters;
#endif
    RrPictures::Plant(&parameters);
#endif
    const NVSDK_NGX_Result evaluation = NGX_D3D12_EVALUATE_DLSSD_EXT(list, feature_, parameters_, &parameters);
#if defined(RENODX_TW_TEST_DLSS_TIMING)
    if (test_times_) {
      list->EndQuery(test_times_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
      list->ResolveQueryData(test_times_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, test_ticks_.Get(), 0);
    }
#endif
    for (UINT index = 0; index < barrier_count; ++index) std::swap(barriers[index].Transition.StateBefore, barriers[index].Transition.StateAfter);
    list->ResourceBarrier(barrier_count, barriers.data());
#if __has_include("rt_recorder_build.h")
    if (!NVSDK_NGX_FAILED(evaluation)) {
      const auto& mirrors = guides_.mirrors.TestPlanes();
      pictures_.Record(device_.Get(), list, pictured,
                       {.preset = request.preset,
                        .output_width = request.output_width,
                        .output_height = request.output_height,
                        .paths_frame = request.paths_frame,
                        .mirror_motion = mirrors[0].Get(),
                        .mirror_normal = mirrors[1].Get()});
    }
#endif
    if (const HRESULT closed = list->Close(); FAILED(closed)) {
      return Fail(std::format("Ray Reconstruction: D3D12 stopped (its list's close 0x{:08X})", static_cast<uint32_t>(closed)));
    }
    if (NVSDK_NGX_FAILED(evaluation)) {
      // This list, which can hold the feature's creation, does not run: the feature is made again before its next use.
      created_ = {};
#if defined(RENODX_TW_TEST_DLSS_TIMING)
      test_timed_width_ = 0;
#endif
      Refuse(key, std::format("Ray Reconstruction's evaluation failed (0x{:08X})", static_cast<uint32_t>(evaluation)));
      return false;
    }
    evaluated_ = true;
    first_frame_ = false;
    status_ = "DLSS Ray Reconstruction active (D3D12)";
    return true;
  }

#if defined(RENODX_TW_TEST_DLSS_TIMING)
  // Test builds only (RENODX_TW_CONTROL_DEFINES, as ngx_backend.hpp's): the GPU time of the motion's copy, where one runs, and
  // NVIDIA's evaluation together, logged at the next request (the test waits for each answer first).
  ComPtr<ID3D12QueryHeap> test_times_;
  ComPtr<ID3D12Resource> test_ticks_;
  UINT test_timed_width_ = 0;  // the timed request's input (0: none waits)
#endif

  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  std::array<Slot, SLOTS> slots_;
  size_t next_slot_ = 0;
  ComPtr<ID3D12Fence> own_fence_;  // this queue's progress (the slots' reuse)
  uint64_t own_value_ = 0;
  bool evaluated_ = false;
  HANDLE event_ = nullptr;
  std::array<ComPtr<ID3D12Resource>, INPUT_COUNT> inputs_;
  MotionXy motion_xy_;  // inputs_[MOTION] as NVIDIA takes it
  RrGuides guides_;     // what the mirrors show, and the fog, over the inputs
  ComPtr<ID3D12Resource> hit_distance_;  // the specular hit distance (none: not shared)
  ComPtr<ID3D12Resource> sun_;           // rt_sun (none: not shared)
  std::array<ComPtr<ID3D12Resource>, EXTRA_INPUTS> extra_;  // the optional inputs (none: not shared)
  ComPtr<ID3D12Fence> fence_;  // the addon's
  NVSDK_NGX_Parameter* parameters_ = nullptr;
  NVSDK_NGX_Handle* feature_ = nullptr;
  Key created_ = {};                    // what feature_ was created for
  std::map<Key, std::string> refused_;  // what NVIDIA refused on this set, and why: 100 % and the mode's size can both be
  std::optional<Key> tried_;            // what it refused once: the next evaluation asks again
  bool initialized_ = false;
  bool failed_ = false;
  bool first_frame_ = true;
  std::chrono::steady_clock::time_point last_time_;  // of the last evaluation
  std::string status_ = "Ray Reconstruction off";
#if __has_include("rt_recorder_build.h")
  RrPictures pictures_;
#endif
};

}  // namespace twattila::dlaa_helper
