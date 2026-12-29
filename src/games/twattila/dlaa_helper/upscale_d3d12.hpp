/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>

#include "../dlaa_bridge.h"
#include "./fsr_create_lock.hpp"
#include "./gpu_completion.hpp"
#include "./motion_xy.hpp"
#include "./rr_d3d12.hpp"
#include "./xess_runtime.hpp"
// AMD's FSR SDK (build.ps1 adds it when build\downloads\fsr holds it): loaded at run time, its amd_fidelityfx_loader_dx12.dll
// and amd_fidelityfx_upscaler_dx12.dll next to the helper. Its Kits\FidelityFX\docs\license.md names these headers and its
// signedbin DLLs under MIT (the files it does not name: AMD's binary-only licence); it ships with the DLLs.
#if __has_include(<ffx_api.h>)
#include <dx12/ffx_api_dx12.h>
#include <ffx_api_loader.h>
#include <ffx_upscale.h>
#define RENODX_FSR_SDK 1
#endif
// Intel's XeSS SDK (Intel Simplified Software License; build.ps1 adds it when build\downloads\xess holds it): loaded at run
// time, its libxess.dll next to the helper, which needs the Visual C++ runtime (xess_runtime.hpp).
#if __has_include(<xess/xess_d3d12.h>)
#include <xess/xess_d3d12.h>
#define RENODX_XESS_SDK 1
#endif

// The DLAA helper's other upscalers, on the shared textures DLSS reads (linear colour, depth 0 near, motion in render
// pixels toward the last frame, un-jittered), as Ray Reconstruction runs (rr_d3d12.hpp): a D3D12 queue of its own waits for
// the addon's fence value, runs them and signals the next. The jitter is the bridge's as it is: the picture's move in
// pixels (x right, y down), the formula AMD and Intel both document (a shear of +2 x / width, -2 y / height in clip space).
namespace twattila::dlaa_helper {

#if defined(RENODX_FSR_SDK)
static_assert(dlaa_bridge::FSR_INPUT_REACTIVE == FFX_API_QUERY_RESOURCE_INPUT_REACTIVEMASK
              && dlaa_bridge::FSR_INPUT_COMPOSITION == FFX_API_QUERY_RESOURCE_INPUT_TRANSPARENCYCOMPOSITION);
#endif

class Upscaler12 {
 public:
  // A D3D12 device on the game's GPU and `backend`'s DLL (dlaa_bridge::UPSCALER_*) from `folder`; false: unavailable (the
  // status says why). `details` (Log Details): AMD's checker looks at the inputs, its lines go into the log.
  bool Initialize(IDXGIAdapter1* adapter, const std::wstring& folder, uint32_t backend, bool details = false) {
    if (failed_) return false;
    if (device_) return true;
    backend_ = backend;
    details_ = details;
    // Not for good: tried again while it is asked for (MakeOwnDevice).
    // RENODX_TW_TEST_UPSCALER_REFUSED=<k> (tests): the process's first k are refused.
    static std::atomic_long test_refusals = TestCallAt(L"RENODX_TW_TEST_UPSCALER_REFUSED");
    ComPtr<ID3D12Device> device;
    HRESULT made = DXGI_ERROR_DEVICE_REMOVED;
    if (test_refusals.fetch_sub(1, std::memory_order_relaxed) <= 0) {
      made = MakeOwnDevice(adapter, &device);
    }
    if (FAILED(made)) {
      status_ = std::format("Upscaling: no D3D12 device on the game's GPU (0x{:08X})", static_cast<uint32_t>(made));
      return false;
    }
    // FSR 4's shaders are cs_6_6 [AMD: FidelityFX SDK 2.4.0 super-resolution-ml.md:45-49], which Windows 10's own D3D12 does not take:
    // the helper's Agility SDK there, as ray tracing's device. AMD's cards alone run FSR 4. Not to be had: FSR 3.1 on Windows' device.
    DXGI_ADAPTER_DESC1 card = {};
    adapter->GetDesc1(&card);
    D3D12_FEATURE_DATA_SHADER_MODEL shader_model = {.HighestShaderModel = D3D_SHADER_MODEL_6_6};
    bool too_old = card.VendorId == 0x1002
                   && (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shader_model, sizeof(shader_model)))
                       || shader_model.HighestShaderModel < D3D_SHADER_MODEL_6_6);
#if defined(CONTROL_FSR_AGILITY)  // tests only: on every card
    too_old = true;
#endif
    if (backend == dlaa_bridge::UPSCALER_FSR && too_old) {
      ComPtr<ID3D12SDKConfiguration1> configuration;
      ComPtr<ID3D12DeviceFactory> factory;
      ComPtr<ID3D12Device> newer;
      HRESULT made = D3D12GetInterface(SDK_CONFIGURATION, IID_PPV_ARGS(configuration.GetAddressOf()));
      if (SUCCEEDED(made)) {
        made = configuration->CreateDeviceFactory(AGILITY_SDK_VERSION, AGILITY_SDK_PATH, IID_PPV_ARGS(factory.GetAddressOf()));
      }
      if (SUCCEEDED(made)) {
        made = factory->SetFlags(D3D12_DEVICE_FACTORY_FLAG_DISALLOW_STORING_NEW_DEVICE_AS_SINGLETON);
      }
      if (SUCCEEDED(made)) {
        made = factory->CreateDevice(adapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(newer.GetAddressOf()));
      }
      shader_model.HighestShaderModel = D3D_SHADER_MODEL_6_6;
      if (SUCCEEDED(made)) {
        made = newer->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shader_model, sizeof(shader_model));
      }
      if (SUCCEEDED(made) && shader_model.HighestShaderModel >= D3D_SHADER_MODEL_6_6) {
        device = std::move(newer);
        runtime_note_ = ", on the Agility SDK's D3D12";
      } else {
        // Which step failed: a player's log is the only place that can tell.
        runtime_note_ = std::format(", no shader model 6.6 (the Agility SDK's D3D12: 0x{:08X})", static_cast<uint32_t>(made));
      }
    }
    const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    if (FAILED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(queue_.GetAddressOf())))
        || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(own_fence_.GetAddressOf())))) {
      return Fail("Upscaling: no D3D12 queue");
    }
    for (Slot& slot : slots_) {
      if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(slot.allocator.GetAddressOf())))
          || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.allocator.Get(), nullptr,
                                              IID_PPV_ARGS(slot.list.GetAddressOf())))
          || FAILED(slot.list->Close())) {
        return Fail("Upscaling: no D3D12 command lists");
      }
    }
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (event_ == nullptr) return Fail("Upscaling: no completion event");
    if (backend == dlaa_bridge::UPSCALER_FSR) {
#if defined(RENODX_FSR_SDK)
      library_ = LoadLibraryExW((folder + L"\\amd_fidelityfx_loader_dx12.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
      if (library_ == nullptr) return Fail("AMD FSR Upscaling: amd_fidelityfx_loader_dx12.dll not found next to the helper");
      ffxLoadFunctions(&fsr_, library_);
      if (fsr_.CreateContext == nullptr || fsr_.DestroyContext == nullptr || fsr_.Query == nullptr || fsr_.Dispatch == nullptr) {
        return Fail("AMD FSR Upscaling: amd_fidelityfx_loader_dx12.dll is not the expected one");
      }
#else
      return Fail("AMD FSR Upscaling is not in this helper's build");
#endif
    } else if (backend == dlaa_bridge::UPSCALER_XESS) {
#if defined(RENODX_XESS_SDK)
      const std::wstring path = folder + L"\\libxess.dll";
      library_ = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
      if (library_ == nullptr) {
        // Its file there, what it imports not.
        return Fail(GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES ? std::format("XeSS-SR: install the {}", XESS_RUNTIME)
                                                                                : std::string("XeSS-SR: libxess.dll not found next to the helper"));
      }
      runtime_note_ = OldXessRuntime();
      const auto load = [this](auto* function, const char* name) {
        *function = reinterpret_cast<std::remove_pointer_t<decltype(function)>>(GetProcAddress(library_, name));
        return *function != nullptr;
      };
      if (!load(&xess_.create, "xessD3D12CreateContext") || !load(&xess_.build, "xessD3D12BuildPipelines") || !load(&xess_.init, "xessD3D12Init")
          || !load(&xess_.execute, "xessD3D12Execute") || !load(&xess_.destroy, "xessDestroyContext")
          || !load(&xess_.optimal, "xessGetOptimalInputResolution") || !load(&xess_.version, "xessGetVersion")
          || !load(&xess_.is_optimal_driver, "xessIsOptimalDriver") || !load(&xess_.logging, "xessSetLoggingCallback")
          || !load(&xess_.driver_version, "xessGetIntelXeFXVersion")) {
        return Fail("XeSS-SR: libxess.dll is not the expected one");
      }
#else
      return Fail("XeSS-SR is not in this helper's build");
#endif
    } else {
      return Fail("Upscaling: an unknown upscaler");
    }
    device_ = std::move(device);
    status_ = "Upscaling ready";
    return true;
  }

  // The addon's textures (handles still open), fence, 1x1 exposure texture and FSR's masks (by FSR_MASK_*; these 0: none; they
  // may stay closed); false: not all could be opened. `keeps_history`: they stand in at once for a set this upscaler ran on
  // (Shared::set_exchange), so its history goes on, as at a new render size (below).
  bool Open(const std::array<uint64_t, UPSCALE_INPUTS>& textures, uint64_t fence, uint64_t exposure,
            const std::array<uint64_t, dlaa_bridge::FSR_MASKS>& masks = {}, bool keeps_history = false) {
    Close();
    if (!device_) return false;
    for (size_t index = 0; index < UPSCALE_INPUTS; ++index) {
      if (FAILED(device_->OpenSharedHandle(reinterpret_cast<HANDLE>(textures[index]), IID_PPV_ARGS(inputs_[index].GetAddressOf())))) {
        Close();
        return false;
      }
    }
    if (FAILED(device_->OpenSharedHandle(reinterpret_cast<HANDLE>(fence), IID_PPV_ARGS(fence_.GetAddressOf())))) {
      Close();
      return false;
    }
    if (exposure != 0) device_->OpenSharedHandle(reinterpret_cast<HANDLE>(exposure), IID_PPV_ARGS(exposure_.GetAddressOf()));
    for (size_t index = 0; index < masks.size(); ++index) {
      if (masks[index] != 0) device_->OpenSharedHandle(reinterpret_cast<HANDLE>(masks[index]), IID_PPV_ARGS(masks_[index].GetAddressOf()));
    }
    motion_xy_.Open(device_.Get(), inputs_[MOTION].Get());
    if (!keeps_history) {
      first_frame_ = true;
    }
    return true;
  }

  // Its commands done, the textures let go; the context stays for a next set of the same output size.
  void Close() {
    WaitForGpuBeforeRelease(own_fence_.Get(), event_, own_value_, GPU_WAIT_TIMEOUT, "FSR / XeSS upscaling");
    motion_xy_.Close();
    inputs_ = {};
    exact_ = {};
    exact_size_ = {};
    exposure_.Reset();
    masks_ = {};
    fence_.Reset();
  }

  // One request: the queue waits for the addon's fence value, the upscaler runs, the next value is signalled (also when it
  // could not run, so the game never waits for nothing). False: it did not run; the first requests don't (its context is made
  // beside them: a cold start of FSR 4 or of XeSS's kernels is long, and over 20 s the addon would give up on the helper).
  bool Evaluate(const Request& request) {
    if (!fence_ || !queue_) return false;
    Slot& slot = slots_[next_slot_];
    next_slot_ = (next_slot_ + 1) % SLOTS;
    bool evaluated = false;
    const bool recorded = [&] {
      if (failed_) return false;
      // Its last use not proven done on a live device: its allocator still feeds the GPU, nothing is recorded. This request
      // only (the next asks again, its history new: the game's GPU can be seconds behind); the status stays, nothing here
      // writes the running one again.
      const auto unfinished = [&] {
        first_frame_ = true;
        return false;
      };
      if (!WaitForGpu(own_fence_.Get(), event_, slot.value, GPU_WAIT_TIMEOUT)) return unfinished();
      if (maker_.joinable()) {
        if (making_.load()) return false;
        maker_.join();
        if (!make_error_.empty()) return Fail(make_error_.c_str());
#if defined(RENODX_FSR_SDK)
        if (backend_ == dlaa_bridge::UPSCALER_FSR) {
          ffxQueryGetProviderVersion provider = {.header = {.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION}};
          fsr_.Query(&fsr_context_, &provider.header);
          fsr_exact_inputs_ = provider.versionName != nullptr && std::strtoul(provider.versionName, nullptr, 10) >= 4u;
          status_ = std::format("AMD FSR Upscaling {} active{}{} (started in {:.1f} s)", (provider.versionName != nullptr ? provider.versionName : "?"),
                                (made_infinite_far_ ? ", infinite depth" : ""), runtime_note_, make_seconds_);
          // Which inputs this version takes [AMD's sample: fsrapirendermodule.cpp:436-462]. Only FFX_API_RETURN_OK counts: an old
          // driver's provider answers "no support" with every bit set (ffx_query_fallback.cpp:216-222), as AMD's Unreal plugin asks.
          ffxQueryDescUpscaleGetResourceRequirements requirements = {
              .header = {.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GET_RESOURCE_REQUIREMENTS}};
          if (const ffxReturnCode_t asked = FfxCaught([&] { return fsr_.Query(&fsr_context_, &requirements.header); }); asked == FFX_API_RETURN_OK) {
            fsr_inputs_ = static_cast<uint32_t>(requirements.required_resources | requirements.optional_resources);
          } else {
            status_ += std::format(", no masks (it does not say what it takes, code {})", asked);
          }
        }
#endif
        first_frame_ = true;
      }
      // FSR: a context for each output size (any render size up to it) and depth kind (UE's infinite far plane: the
      // projection's [10] is 1; it changes at load only). XeSS: one context, initialized for each output size, exposure kind
      // and the setting that takes the render size (below).
      const bool infinite_far = request.view_to_clip[10] == 1.f;
      bool new_context = made_width_ == 0
                         || (backend_ == dlaa_bridge::UPSCALER_FSR
                             && (made_width_ != request.output_width || made_height_ != request.output_height || made_infinite_far_ != infinite_far));
#if defined(RENODX_XESS_SDK)
      // The exposure came or went while its kernels were built: their flags "must be identical" to the first start's
      // [Intel: xess_d3d12.h xessD3D12BuildPipelines]. Tests only: CONTROL_XESS_FLAGS_DIFFER starts it all the same.
#if !defined(CONTROL_XESS_FLAGS_DIFFER)
      new_context = new_context || (backend_ == dlaa_bridge::UPSCALER_XESS && inited_width_ == 0 && xess_flags_ != XessFlags(request));
#endif
#endif
      if (new_context) {
        if (!WaitForGpu(own_fence_.Get(), event_, own_value_, GPU_WAIT_TIMEOUT)) return unfinished();
        DestroyContext();
        made_width_ = request.output_width;
        made_height_ = request.output_height;
        made_infinite_far_ = infinite_far;
        status_ = "Upscaling starting";
#if defined(RENODX_XESS_SDK)
        xess_flags_ = XessFlags(request);
#endif
        making_.store(true);
        maker_ = std::thread([this] {
          const auto started = std::chrono::steady_clock::now();
#if defined(RENODX_XESS_SDK)
          if (backend_ == dlaa_bridge::UPSCALER_XESS) {
            if (const xess_result_t made = xess_.create(device_.Get(), &xess_context_); made < XESS_RESULT_SUCCESS) {
              make_error_ = std::format("XeSS-SR could not start on this GPU or driver (code {})", static_cast<int>(made));
            } else {
              xess_.logging(xess_context_, XESS_LOGGING_LEVEL_ERROR,
                            [](const char* message, xess_logging_level_t) { reshade::log::message(reshade::log::level::warning, message); });
              if (const xess_result_t built = xess_.build(xess_context_, nullptr, true, xess_flags_); built < XESS_RESULT_SUCCESS) {
                make_error_ = std::format("XeSS-SR could not build its pipelines (code {})", static_cast<int>(built));
              }
              // A notice, no failure [Intel: xess_sr_developer_guide_english.md "Driver Verification"].
              xess_old_driver_ = xess_.is_optimal_driver(xess_context_) == XESS_RESULT_WARNING_OLD_DRIVER;
            }
          }
#endif
#if defined(RENODX_FSR_SDK)
          ffxCreateBackendDX12Desc backend = {.header = {.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12}, .device = device_.Get()};
          ffxCreateContextDescUpscaleVersion version = {
              .header = {.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION, .pNext = &backend.header},
              .version = FFX_UPSCALER_VERSION,
          };
          ffxCreateContextDescUpscale create = {
              .header = {.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, .pNext = &version.header},
              // Depth 0 near (no DEPTH_INVERTED); DEPTH_INFINITE for an infinite far plane (src: ffx_upscale.h:53, FSR SDK
              // 2.4.0). Dynamic resolution: any render size up to the output's.
              .flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE | FFX_UPSCALE_ENABLE_DYNAMIC_RESOLUTION
                       | (made_infinite_far_ ? static_cast<uint32_t>(FFX_UPSCALE_ENABLE_DEPTH_INFINITE) : 0u)
                       | (debug_view_ ? static_cast<uint32_t>(FFX_UPSCALE_ENABLE_DEBUG_VISUALIZATION) : 0u)
                       | (details_ ? static_cast<uint32_t>(FFX_UPSCALE_ENABLE_DEBUG_CHECKING) : 0u),
              .maxRenderSize = {.width = made_width_, .height = made_height_},
              .maxUpscaleSize = {.width = made_width_, .height = made_height_},
              .fpMessage = (details_ ? &FfxMessage : nullptr),
          };
          if (backend_ == dlaa_bridge::UPSCALER_FSR) {
            const std::unique_lock create_lock(rrg_create_lock, RRG_CREATE_WAIT);
            if (const ffxReturnCode_t made = FfxCaught([&] { return fsr_.CreateContext(&fsr_context_, &create.header, nullptr); }); made != FFX_API_RETURN_OK) {
              make_error_ = std::format("AMD FSR Upscaling could not start (code {})", made);
            }
          }
#endif
          make_seconds_ = std::chrono::duration<float>(std::chrono::steady_clock::now() - started).count();
          making_.store(false);
        });
        return false;
      }
#if defined(RENODX_XESS_SDK)
      if (backend_ == dlaa_bridge::UPSCALER_XESS) {
        const xess_2d_t output = {.x = request.output_width, .y = request.output_height};
        const auto takes = [&](xess_quality_settings_t quality) {
          xess_2d_t optimal = {};
          xess_2d_t least = {};
          xess_2d_t most = {};
          return xess_.optimal(xess_context_, &output, quality, &optimal, &least, &most) >= XESS_RESULT_SUCCESS && request.width >= least.x
                 && request.width <= most.x && request.height >= least.y && request.height <= most.y;
        };
        const uint32_t flags = XessFlags(request);
        const bool new_init = inited_width_ != request.output_width || inited_height_ != request.output_height || xess_flags_ != flags;
        if (new_init || !takes(quality_)) {
          // The first setting that takes it, the last when none does.
          xess_quality_settings_t quality = XESS_QUALITY_SETTING_ULTRA_PERFORMANCE;
          for (const auto candidate : {XESS_QUALITY_SETTING_AA, XESS_QUALITY_SETTING_ULTRA_QUALITY_PLUS, XESS_QUALITY_SETTING_ULTRA_QUALITY,
                                       XESS_QUALITY_SETTING_QUALITY, XESS_QUALITY_SETTING_BALANCED, XESS_QUALITY_SETTING_PERFORMANCE}) {
            if (takes(candidate)) {
              quality = candidate;
              break;
            }
          }
          if (new_init || quality != quality_) {
            // Here, not beside the requests (no frame without it: the render scale would go back to 100%, where another
            // setting is needed, for good): the kernels are built, this takes milliseconds.
            if (!WaitForGpu(own_fence_.Get(), event_, own_value_, GPU_WAIT_TIMEOUT)) return unfinished();
            xess_flags_ = flags;
            const xess_d3d12_init_params_t init = {.outputResolution = output, .qualitySetting = quality, .initFlags = flags};
            if (const xess_result_t inited = xess_.init(xess_context_, &init); inited < XESS_RESULT_SUCCESS) {
              return Fail(std::format("XeSS-SR could not start at this size (code {})", static_cast<int>(inited)).c_str());
            }
            quality_ = quality;
            inited_width_ = request.output_width;
            inited_height_ = request.output_height;
            first_frame_ = true;
            xess_version_t version = {};
            xess_.version(&version);
            status_ = std::format("XeSS-SR {}.{}.{} active (quality setting {}, started in {:.1f} s){}{}", version.major, version.minor, version.patch,
                                  static_cast<int>(quality), make_seconds_,
                                  (xess_old_driver_ ? "; a newer graphics driver is recommended for XeSS" : ""), runtime_note_);
            // On an Intel GPU the newer of this kit's and the driver's own runs [Intel: xess_sr_developer_guide_english.md:113-124].
            xess_version_t driver = {};
            xess_.driver_version(xess_context_, &driver);
            reshade::log::message(reshade::log::level::info,
                                  std::format("[TW DLAA helper] XeSS-SR {}.{}.{}; Intel's library that runs: {}.{}.{} (0.0.0: not an Intel GPU).", version.major,
                                              version.minor, version.patch, driver.major, driver.minor, driver.patch)
                                      .c_str());
          }
        }
      }
#endif
      // Another drawn size: FSR 4's copies of the last one go once the GPU has done with them.
      if (fsr_exact_inputs_ && exact_size_ != std::array<uint32_t, 2>{request.width, request.height}) {
        if (!WaitForGpu(own_fence_.Get(), event_, own_value_, GPU_WAIT_TIMEOUT)) return unfinished();
        exact_ = {};
        exact_size_ = {request.width, request.height};
        exact_refused_ = false;
      }
      ID3D12GraphicsCommandList* list = slot.list.Get();
      HRESULT list_reset = slot.allocator->Reset();
      if (SUCCEEDED(list_reset)) list_reset = list->Reset(slot.allocator.Get(), nullptr);
      if (FAILED(list_reset)) return Fail(std::format("Upscaling: D3D12 stopped (its list's reset 0x{:08X})", static_cast<uint32_t>(list_reset)));
      ID3D12Resource* motion = motion_xy_.Record(list, request.width, request.height);
      ID3D12Resource* exposure = nullptr;
#if defined(RENODX_XESS_SDK)
      if (backend_ == dlaa_bridge::UPSCALER_XESS && xess_flags_ == XESS_INIT_FLAG_EXPOSURE_SCALE_TEXTURE) exposure = exposure_.Get();
#endif
      const auto mask = [&](dlaa_bridge::FsrMask index, uint32_t bit) {
        return (request.fsr_masks && (fsr_inputs_ & bit) != 0u) ? masks_[index].Get() : nullptr;
      };
      // What FSR and XeSS read, by FSR_READ_*.
      std::array<ID3D12Resource*, FSR_READS> read = {inputs_[COLOR].Get(), inputs_[DEPTH].Get(), motion,
                                                     mask(dlaa_bridge::FSR_MASK_REACTIVE, dlaa_bridge::FSR_INPUT_REACTIVE),
                                                     mask(dlaa_bridge::FSR_MASK_COMPOSITION, dlaa_bridge::FSR_INPUT_COMPOSITION)};
      // FSR 4 gets pictures as big as the drawn part: its texture "should match the resolution at which the application is performing its
      // rendering" [AMD: FidelityFX SDK 2.4.0 super-resolution-ml.md:126]. Her sample hands bigger ones, as ours are below 100 % where the
      // upscaler runs behind the tone mapper, but the driver's FSR 4.1.2 breaks the picture with those (her open issue 218). Every copy, or
      // none: the shared pictures then, said once.
      std::array<ID3D12Resource*, FSR_READS> exact = read;
      if (fsr_exact_inputs_ && !exact_refused_) {
        for (size_t index = 0; index < FSR_READS && !exact_refused_; ++index) {
          if (read[index] == nullptr) continue;
          D3D12_RESOURCE_DESC desc = read[index]->GetDesc();
          if (desc.Width <= request.width && desc.Height <= request.height) continue;
          desc.Alignment = 0;
          desc.Width = request.width;
          desc.Height = request.height;
          desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
          desc.Flags = D3D12_RESOURCE_FLAG_NONE;
          const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
          if (!exact_[index]) {
            exact_refused_ = FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                                     IID_PPV_ARGS(exact_[index].GetAddressOf())));
          }
          exact[index] = exact_[index].Get();
        }
        if (exact_refused_) {
          reshade::log::message(reshade::log::level::warning,
                                std::format("[TW DLAA helper] FSR 4: no memory for its inputs at {} x {}: it reads the bigger ones.", request.width, request.height).c_str());
        } else {
          std::array<D3D12_RESOURCE_BARRIER, 2 * FSR_READS> moves;
          UINT move_count = 0;
          for (size_t index = 0; index < FSR_READS; ++index) {
            if (exact[index] == read[index]) continue;
            for (const auto& [resource, state] : {std::pair{read[index], D3D12_RESOURCE_STATE_COPY_SOURCE}, std::pair{exact[index], D3D12_RESOURCE_STATE_COPY_DEST}}) {
              moves[move_count++] = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                     .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                    .StateBefore = D3D12_RESOURCE_STATE_COMMON, .StateAfter = state}};
            }
          }
          if (move_count != 0) {
            list->ResourceBarrier(move_count, moves.data());
            const D3D12_BOX drawn = {.right = request.width, .bottom = request.height, .back = 1};
            for (size_t index = 0; index < FSR_READS; ++index) {
              if (exact[index] == read[index]) continue;
              const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = read[index], .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
              const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = exact[index], .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
              list->CopyTextureRegion(&to, 0, 0, 0, &from, &drawn);
            }
            for (UINT index = 0; index < move_count; ++index) std::swap(moves[index].Transition.StateBefore, moves[index].Transition.StateAfter);
            list->ResourceBarrier(move_count, moves.data());
          }
          read = exact;
        }
      }
      std::array<D3D12_RESOURCE_BARRIER, FSR_READS + 2> barriers;
      UINT barrier_count = 0;
      const auto use = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES state) {
        if (resource == nullptr) return;
        barriers[barrier_count++] = {
            .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
            .Transition = {
                .pResource = resource,
                .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                .StateBefore = D3D12_RESOURCE_STATE_COMMON,
                .StateAfter = state,
            },
        };
      };
      use(inputs_[OUTPUT].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
      use(exposure, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
      for (ID3D12Resource* resource : read) use(resource, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
      list->ResourceBarrier(barrier_count, barriers.data());
      // Not at a new render size: both keep their history at the output's size and ask for a reset only where the scene or
      // the camera jumps (AMD's super-resolution-upscaler.md "Camera jump cuts"; Intel's xess_sr_developer_guide_english.md
      // :360-362), FSR's context being made for dynamic resolution.
      const bool reset = request.reset || first_frame_;
#if defined(RENODX_XESS_SDK)
      if (backend_ == dlaa_bridge::UPSCALER_XESS) {
        const xess_d3d12_execute_params_t execute = {
            .pColorTexture = inputs_[COLOR].Get(),
            .pVelocityTexture = motion,
            .pDepthTexture = inputs_[DEPTH].Get(),
            .pExposureScaleTexture = exposure,
            .pOutputTexture = inputs_[OUTPUT].Get(),
            .jitterOffsetX = request.jitter_x,
            .jitterOffsetY = request.jitter_y,
            .exposureScale = 1.f,
            .resetHistory = (reset ? 1u : 0u),
            .inputWidth = request.width,
            .inputHeight = request.height,
        };
        const xess_result_t executed = xess_.execute(xess_context_, list, &execute);
        evaluated = executed >= XESS_RESULT_SUCCESS;
        if (!evaluated) status_ = std::format("XeSS-SR: its evaluation failed at {} x {} (code {})", request.width, request.height, static_cast<int>(executed));
      }
#endif
#if defined(RENODX_FSR_SDK)
      // The camera from the row-vector matrix (the jitter only moves its column 2): near and far from its z row.
      const auto& projection = request.view_to_clip;
      const float near_plane = (projection[10] != 0.f ? -projection[14] / projection[10] : 0.09997847f);
      const auto now = std::chrono::steady_clock::now();
      // Its automatic exposure alone follows the time [AMD: super-resolution-upscaler.md, "Frame Time Delta Input"]; a test compares pictures.
      static const bool test_fixed_time = TestCallAt(L"RENODX_TW_TEST_FSR_FIXED_TIME") != 0;
      const ffxDispatchDescUpscale dispatch = {
          .header = {.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE},
          .commandList = list,
          .color = ffxApiGetResourceDX12(read[FSR_READ_COLOR], FFX_API_RESOURCE_STATE_COMPUTE_READ),
          .depth = ffxApiGetResourceDX12(read[FSR_READ_DEPTH], FFX_API_RESOURCE_STATE_COMPUTE_READ),
          .motionVectors = ffxApiGetResourceDX12(read[FSR_READ_MOTION], FFX_API_RESOURCE_STATE_COMPUTE_READ),
          // None (null): not written for this frame, or this version takes none [AMD: super-resolution-upscaler.md:156-166].
          .reactive = ffxApiGetResourceDX12(read[FSR_READ_REACTIVE], FFX_API_RESOURCE_STATE_COMPUTE_READ),
          .transparencyAndComposition = ffxApiGetResourceDX12(read[FSR_READ_COMPOSITION], FFX_API_RESOURCE_STATE_COMPUTE_READ),
          .output = ffxApiGetResourceDX12(inputs_[OUTPUT].Get(), FFX_API_RESOURCE_STATE_UNORDERED_ACCESS),
          .jitterOffset = {.x = request.jitter_x, .y = request.jitter_y},
          .motionVectorScale = {.x = 1.f, .y = 1.f},
          .renderSize = {.width = request.width, .height = request.height},
          .upscaleSize = {.width = request.output_width, .height = request.output_height},
          // src: ffx_upscale.h:102-103 (FSR SDK 2.4.0), "an additional sharpening pass", its sharpness "between 0
          // and 1, where 0 is no additional sharpness". ours: no pass at 0 (the picture as before the slider worked;
          // a pass at 0 still sharpens: the FSR 3.1 provider's ffx_fsr3upscaler.cpp:1109 maps the value to RCAS's
          // stops, 0 the weakest of them).
          .enableSharpening = request.sharpness > 0.f,
          .sharpness = request.sharpness,
          .frameTimeDelta = ((first_frame_ || test_fixed_time) ? 16.698658f : std::chrono::duration<float, std::milli>(now - last_time_).count()),
          .preExposure = 1.f,
          .reset = reset,
          .cameraNear = near_plane,
          // Infinite: no far plane, not a made-up 100 km one (src: ffx_fsr3upscaler.cpp:717-756, its depth to view depth
          // under DEPTH_INFINITE takes the near plane alone).
          .cameraFar = (made_infinite_far_ ? std::numeric_limits<float>::max()
                                           : projection[10] * near_plane / (projection[10] - 1.f)),
          .cameraFovAngleVertical = 2.f * std::atan(1.f / projection[5]),
          // src: ffx_upscale.h:110, "The scale factor to convert view space units to meters" (the FSR 3.1 provider's
          // depth thresholds are metres: ffx_fsr3upscaler_common.h:41-43, :319; ffx_fsr3upscaler_accumulate.h:50).
          .viewSpaceToMetersFactor = request.metres_per_unit,
          .flags = (debug_view_ ? static_cast<uint32_t>(FFX_UPSCALE_FLAG_DRAW_DEBUG_VIEW) : 0u),
      };
      last_time_ = now;
      if (backend_ == dlaa_bridge::UPSCALER_FSR) {
        evaluated = FfxCaught([&] { return fsr_.Dispatch(&fsr_context_, &dispatch.header); }) == FFX_API_RETURN_OK;
        if (!evaluated) status_ = "AMD FSR Upscaling: its evaluation failed";
      }
#endif
      for (UINT index = 0; index < barrier_count; ++index) std::swap(barriers[index].Transition.StateBefore, barriers[index].Transition.StateAfter);
      list->ResourceBarrier(barrier_count, barriers.data());
      if (const HRESULT closed = list->Close(); FAILED(closed)) {
        return Fail(std::format("Upscaling: D3D12 stopped (its list's close 0x{:08X})", static_cast<uint32_t>(closed)));
      }
      if (std::exchange(first_frame_, false)) {
        reshade::log::message(reshade::log::level::info, "[TW DLAA helper] FSR / XeSS: a new history.");
      }
      return true;
    }();
    queue_->Wait(fence_.Get(), request.value);
    if (recorded) {
      ID3D12CommandList* lists[] = {slot.list.Get()};
      queue_->ExecuteCommandLists(1, lists);
    }
    queue_->Signal(fence_.Get(), request.value + 1);
    queue_->Signal(own_fence_.Get(), ++own_value_);
    slot.value = own_value_;
    return evaluated;
  }

  // Initialize makes no device any more: made (it can be lost since: Lost), or refused for good.
  [[nodiscard]] bool Settled() const { return device_ != nullptr || failed_; }
  // A GPU reset removed its device (the helper makes a new one).
  [[nodiscard]] HRESULT RemovedReason() const { return device_ ? device_->GetDeviceRemovedReason() : S_OK; }
  [[nodiscard]] bool Lost() const { return FAILED(RemovedReason()); }
  [[nodiscard]] uint32_t Backend() const { return backend_; }
  // FSR's inputs as Shared::fsr_inputs has them (0: no FSR context, or it did not say).
  [[nodiscard]] uint32_t FsrInputs() const { return fsr_inputs_; }
  [[nodiscard]] const std::string& Status() const { return status_; }
  // Its context still being made on its own thread: the destructor would wait for it.
  [[nodiscard]] bool Making() const { return making_.load(); }

  ~Upscaler12() {
    if (maker_.joinable()) maker_.join();
    WaitForGpuBeforeRelease(own_fence_.Get(), event_, own_value_, GPU_WAIT_TIMEOUT, "FSR / XeSS upscaling");
    DestroyContext();
    if (event_ != nullptr) CloseHandle(event_);
    if (library_ != nullptr) FreeLibrary(library_);
  }

 private:
  enum FsrRead : size_t { FSR_READ_COLOR, FSR_READ_DEPTH, FSR_READ_MOTION, FSR_READ_REACTIVE, FSR_READ_COMPOSITION, FSR_READS };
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

  void DestroyContext() {
    motion_xy_.Release();
    fsr_inputs_ = 0;
    fsr_exact_inputs_ = false;
    exact_ = {};
    exact_size_ = {};
#if defined(RENODX_FSR_SDK)
    if (fsr_context_ != nullptr) FfxCaught([&] { return fsr_.DestroyContext(&fsr_context_, nullptr); });
    fsr_context_ = nullptr;
#endif
#if defined(RENODX_XESS_SDK)
    if (xess_context_ != nullptr) xess_.destroy(xess_context_);
    xess_context_ = nullptr;
#endif
  }

  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  std::array<Slot, SLOTS> slots_;
  size_t next_slot_ = 0;
  ComPtr<ID3D12Fence> own_fence_;  // this queue's progress
  uint64_t own_value_ = 0;
  HANDLE event_ = nullptr;
  std::array<ComPtr<ID3D12Resource>, UPSCALE_INPUTS> inputs_;
  MotionXy motion_xy_;               // inputs_[MOTION] as both take it
  ComPtr<ID3D12Resource> exposure_;  // the addon's 1x1 exposure (null: none)
  std::array<ComPtr<ID3D12Resource>, dlaa_bridge::FSR_MASKS> masks_;  // the addon's masks for FSR (null: none)
  uint32_t fsr_inputs_ = 0;
  bool fsr_exact_inputs_ = false;  // FSR 4 runs
  std::array<ComPtr<ID3D12Resource>, FSR_READS> exact_;  // its copies of the drawn part (null: that picture is no bigger)
  std::array<uint32_t, 2> exact_size_ = {};
  bool exact_refused_ = false;  // no memory for them at that size
  ComPtr<ID3D12Fence> fence_;  // the addon's
  uint32_t backend_ = dlaa_bridge::UPSCALER_DLSS;
  HMODULE library_ = nullptr;
  bool details_ = false;  // Log Details at its start
#if defined(RENODX_FSR_SDK)
  ffxFunctions fsr_ = {};
  ffxContext fsr_context_ = nullptr;
  // RENODX_TW_FSR_DEBUG_VIEW (a test switch, never a player's): FSR's debug views in the output, its 3 x 3 grid
  // with the dilated depth in metres top right, red at 25 m (src: ffx_upscale.h:58, :63;
  // ffx_fsr3upscaler_debug_view.h:112-121, :153). Unset: the create and dispatch flags as without it.
  const bool debug_view_ = GetEnvironmentVariableW(L"RENODX_TW_FSR_DEBUG_VIEW", nullptr, 0) != 0;
#endif
#if defined(RENODX_XESS_SDK)
  // No depth flag (0 near), no high-resolution or jittered motion; HDR colour is its default. The addon's exposure where it
  // gives one, else XeSS's own (Intel's xess_sr_developer_guide_english.md :321-329).
  uint32_t XessFlags(const Request& request) const {
    return (request.exposure && exposure_) ? XESS_INIT_FLAG_EXPOSURE_SCALE_TEXTURE : XESS_INIT_FLAG_ENABLE_AUTOEXPOSURE;
  }
  struct {
    decltype(&xessD3D12CreateContext) create = nullptr;
    decltype(&xessD3D12BuildPipelines) build = nullptr;
    decltype(&xessD3D12Init) init = nullptr;
    decltype(&xessD3D12Execute) execute = nullptr;
    decltype(&xessDestroyContext) destroy = nullptr;
    decltype(&xessGetOptimalInputResolution) optimal = nullptr;
    decltype(&xessGetVersion) version = nullptr;
    decltype(&xessIsOptimalDriver) is_optimal_driver = nullptr;
    decltype(&xessSetLoggingCallback) logging = nullptr;
    decltype(&xessGetIntelXeFXVersion) driver_version = nullptr;
  } xess_;
  xess_context_handle_t xess_context_ = nullptr;
  xess_quality_settings_t quality_ = XESS_QUALITY_SETTING_AA;
  uint32_t inited_width_ = 0;
  uint32_t inited_height_ = 0;
  uint32_t xess_flags_ = 0;  // what its kernels and its init were made with
  bool xess_old_driver_ = false;  // the maker writes it; read after the join
#endif
  // The context's maker: it writes the context, make_error_ and make_seconds_; read after the join.
  std::thread maker_;
  std::atomic<bool> making_ = false;
  std::string make_error_;
  float make_seconds_ = 0.f;
  uint32_t made_width_ = 0;
  uint32_t made_height_ = 0;
  bool made_infinite_far_ = false;  // its FSR context's DEPTH_INFINITE
  std::chrono::steady_clock::time_point last_time_;
  bool failed_ = false;
  bool first_frame_ = true;
  std::string status_ = "Upscaling off";
  // The status line's: FSR 4 on Windows 10: whether `device_` is the Agility SDK's, or why not; XeSS: an old Visual C++ runtime.
  std::string runtime_note_;
};

}  // namespace twattila::dlaa_helper
